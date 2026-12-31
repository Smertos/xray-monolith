#pragma once

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>

#include "../../xrProfiler/Profiler.h"

namespace xray::render::r5
{
// Makes products on a thread of its own before the main thread needs them. A product
// that converts to false could not be made.
template <typename Product>
class R5Preparation
{
public:
    // "make" runs on the other thread and must not throw.
    R5Preparation(const char* thread_name, std::function<Product(const std::string&)> make,
        std::size_t max_pending = 32)
        : thread_name_(thread_name), make_(std::move(make)), max_pending_(max_pending)
    {
    }

    ~R5Preparation() { stop(); }

    // From any thread. A name that was asked for or taken before is ignored.
    void request(const std::string& name)
    {
        {
            std::lock_guard lock(mutex_);
            if (stopping_ || clearing_ || waiting_.size() + finished_.size() >= max_pending_ ||
                !known_.insert(name).second)
                return;
            waiting_.push_back(name);
            if (!thread_.joinable())
                thread_ = std::thread([this] { work(); });
        }
        changed_.notify_all();
    }

    // Waits for a product in the making. One that has not been begun is left to the caller.
    Product take(const std::string& name)
    {
        std::unique_lock lock(mutex_);
        if (known_.insert(name).second)
            return {};
        std::erase(waiting_, name);
        changed_.wait(lock, [&] { return in_work_ != name; });
        const auto found = std::ranges::find(finished_, name, &Finished::first);
        if (found == finished_.end())
            return {};
        Product product = std::move(found->second);
        finished_.erase(found);
        return product;
    }

    std::optional<std::pair<std::string, Product>> take_finished()
    {
        std::lock_guard lock(mutex_);
        if (finished_.empty())
            return {};
        std::optional<Finished> result(std::move(finished_.front()));
        finished_.pop_front();
        return result;
    }

    // Forgets everything, so that each name can be asked for again.
    void clear()
    {
        std::unique_lock lock(mutex_);
        clearing_ = true;
        waiting_.clear();
        changed_.wait(lock, [this] { return in_work_.empty(); });
        finished_.clear();
        known_.clear();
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
    }

private:
    using Finished = std::pair<std::string, Product>;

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
            if (product)
                finished_.emplace_back(name, std::move(product));
            in_work_.clear();
            changed_.notify_all();
        }
    }

    const char* thread_name_;
    std::function<Product(const std::string&)> make_;
    std::size_t max_pending_ = 32;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::unordered_set<std::string> known_;
    std::deque<std::string> waiting_;
    std::string in_work_;
    std::deque<Finished> finished_;
    bool stopping_ = false;
    bool clearing_ = false;
    std::thread thread_;
};
} // namespace xray::render::r5
