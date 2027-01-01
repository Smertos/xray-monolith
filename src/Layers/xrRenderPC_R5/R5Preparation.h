#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../xrProfiler/Profiler.h"

namespace xray::render::r5
{
// Bounded FIFO cache of unpacked file bytes shared between a loader thread and the main thread.
class R5ByteCache
{
public:
    R5ByteCache(std::size_t max_entries = 32, std::size_t max_bytes = 24 * 1024 * 1024)
        : max_entries_(max_entries), max_bytes_(max_bytes)
    {
    }

    bool has_or_loaded(const std::string& key) const
    {
        std::lock_guard lock(mutex_);
        return loaded_.contains(key) ||
               std::ranges::any_of(entries_, [&](const Entry& entry) { return entry.first == key; });
    }

    bool contains_cached(const std::string& key) const
    {
        std::lock_guard lock(mutex_);
        return std::ranges::any_of(entries_, [&](const Entry& entry) { return entry.first == key; });
    }

    std::size_t total_bytes() const
    {
        std::lock_guard lock(mutex_);
        return total_bytes_;
    }

    void store(const std::string& key, std::vector<std::uint8_t> bytes)
    {
        std::lock_guard lock(mutex_);
        if (bytes.empty() || bytes.size() > max_bytes_ || loaded_.contains(key) ||
            std::ranges::any_of(entries_, [&](const Entry& entry) { return entry.first == key; }))
            return;
        while (!entries_.empty() &&
               (entries_.size() >= max_entries_ || total_bytes_ + bytes.size() > max_bytes_))
        {
            total_bytes_ -= entries_.front().second.size();
            entries_.pop_front();
        }
        total_bytes_ += bytes.size();
        entries_.emplace_back(key, std::move(bytes));
    }

    // Marks the key loaded and returns any cached bytes, freeing the cache slot.
    std::vector<std::uint8_t> take(const std::string& key)
    {
        std::lock_guard lock(mutex_);
        loaded_.insert(key);
        const auto found = std::ranges::find(entries_, key, &Entry::first);
        if (found == entries_.end())
            return {};
        std::vector<std::uint8_t> bytes = std::move(found->second);
        total_bytes_ -= bytes.size();
        entries_.erase(found);
        return bytes;
    }

    void mark_loaded(const std::string& key)
    {
        std::lock_guard lock(mutex_);
        loaded_.insert(key);
        const auto found = std::ranges::find(entries_, key, &Entry::first);
        if (found != entries_.end())
        {
            total_bytes_ -= found->second.size();
            entries_.erase(found);
        }
    }

    void clear_cached()
    {
        std::lock_guard lock(mutex_);
        entries_.clear();
        total_bytes_ = 0;
    }

    void clear_all()
    {
        std::lock_guard lock(mutex_);
        entries_.clear();
        loaded_.clear();
        total_bytes_ = 0;
    }

private:
    using Entry = std::pair<std::string, std::vector<std::uint8_t>>;

    std::size_t max_entries_;
    std::size_t max_bytes_;
    mutable std::mutex mutex_;
    std::unordered_set<std::string> loaded_;
    std::deque<Entry> entries_;
    std::size_t total_bytes_ = 0;
};

// Makes products on a thread of its own before the main thread needs them. A product
// that converts to false could not be made. Finished products are bounded by count
// and optional byte budget; oldest unused entries are evicted and forgotten.
template <typename Product>
class R5Preparation
{
public:
    // "make" runs on the other thread and must not throw.
    R5Preparation(const char* thread_name, std::function<Product(const std::string&)> make,
        std::size_t max_pending = 32, std::size_t max_finished_bytes = 0,
        std::function<std::size_t(const Product&)> bytes_of = {})
        : thread_name_(thread_name), make_(std::move(make)), bytes_of_(std::move(bytes_of)),
          max_pending_(max_pending), max_finished_bytes_(max_finished_bytes)
    {
    }

    ~R5Preparation() { stop(); }

    // From any thread. Already loaded or queued names are ignored.
    void request(const std::string& name)
    {
        {
            std::lock_guard lock(mutex_);
            if (stopping_ || clearing_ || waiting_.size() >= max_pending_ ||
                loaded_.contains(name) || !known_.insert(name).second)
                return;
            waiting_.push_back(name);
            if (!thread_.joinable())
                thread_ = std::thread([this] { work(); });
        }
        changed_.notify_all();
    }

    // Marks a name as already loaded so future requests skip it and any cached entry is freed.
    void mark_loaded(const std::string& name)
    {
        std::lock_guard lock(mutex_);
        loaded_.insert(name);
        known_.erase(name);
        std::erase(waiting_, name);
        const auto found = std::ranges::find(finished_, name, &Finished::name);
        if (found != finished_.end())
        {
            finished_bytes_ -= found->bytes;
            finished_.erase(found);
        }
    }

    // Waits for a product in the making and marks it loaded. Unstarted names are left to the caller.
    Product take(const std::string& name)
    {
        std::unique_lock lock(mutex_);
        loaded_.insert(name);
        if (!known_.contains(name))
            return {};
        std::erase(waiting_, name);
        changed_.wait(lock, [&] { return in_work_ != name; });
        known_.erase(name);
        const auto found = std::ranges::find(finished_, name, &Finished::name);
        if (found == finished_.end())
            return {};
        Product product = std::move(found->product);
        finished_bytes_ -= found->bytes;
        finished_.erase(found);
        return product;
    }

    bool contains_finished(const std::string& name) const
    {
        std::lock_guard lock(mutex_);
        return std::ranges::any_of(finished_, [&](const Finished& item) { return item.name == name; });
    }

    std::size_t finished_bytes() const
    {
        std::lock_guard lock(mutex_);
        return finished_bytes_;
    }

    // Drops queued and finished items while remembering what is already loaded.
    void clear_prepared()
    {
        std::unique_lock lock(mutex_);
        clearing_ = true;
        waiting_.clear();
        changed_.wait(lock, [this] { return in_work_.empty(); });
        finished_.clear();
        finished_bytes_ = 0;
        known_.clear();
        clearing_ = false;
        changed_.notify_all();
    }

    // Forgets everything, including loaded names, so each name can be asked for again.
    void clear()
    {
        std::unique_lock lock(mutex_);
        clearing_ = true;
        waiting_.clear();
        changed_.wait(lock, [this] { return in_work_.empty(); });
        finished_.clear();
        finished_bytes_ = 0;
        known_.clear();
        loaded_.clear();
        clearing_ = false;
        changed_.notify_all();
    }

    // Later requests are ignored.
    void stop()
    {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
            waiting_.clear();
        }
        changed_.notify_all();
        if (thread_.joinable())
            thread_.join();
        finished_.clear();
        finished_bytes_ = 0;
        known_.clear();
        loaded_.clear();
    }

private:
    struct Finished
    {
        std::string name;
        Product product;
        std::size_t bytes = 0;
    };

    void work()
    {
        profiler::name_thread(thread_name_);
        std::unique_lock lock(mutex_);
        for (;;)
        {
            changed_.wait(lock, [this] { return stopping_ || (!clearing_ && !waiting_.empty()); });
            if (stopping_)
                return;
            in_work_ = std::move(waiting_.front());
            waiting_.pop_front();
            const std::string name = in_work_;
            lock.unlock();
            Product product = make_(name);
            lock.lock();
            if (!stopping_ && !clearing_ && product && known_.contains(name))
            {
                const std::size_t bytes = bytes_of_ ? bytes_of_(product) : 0;
                if (max_finished_bytes_ == 0 || bytes <= max_finished_bytes_)
                {
                    while (!finished_.empty() &&
                           (finished_.size() >= max_pending_ ||
                            (max_finished_bytes_ != 0 &&
                             finished_bytes_ + bytes > max_finished_bytes_)))
                    {
                        known_.erase(finished_.front().name);
                        finished_bytes_ -= finished_.front().bytes;
                        finished_.pop_front();
                    }
                    finished_bytes_ += bytes;
                    finished_.push_back({name, std::move(product), bytes});
                }
                else
                {
                    known_.erase(name);
                }
            }
            in_work_.clear();
            changed_.notify_all();
        }
    }

    const char* thread_name_;
    std::function<Product(const std::string&)> make_;
    std::function<std::size_t(const Product&)> bytes_of_;
    std::size_t max_pending_ = 32;
    std::size_t max_finished_bytes_ = 0;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::unordered_set<std::string> loaded_;
    std::unordered_set<std::string> known_;
    std::deque<std::string> waiting_;
    std::string in_work_;
    std::deque<Finished> finished_;
    std::size_t finished_bytes_ = 0;
    bool stopping_ = false;
    bool clearing_ = false;
    std::thread thread_;
};
} // namespace xray::render::r5
