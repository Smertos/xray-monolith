#pragma once

#include <deque>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xray::render::r5
{
// Lifetime of the model instances handed out by model_Create, as in the legacy
// CModelPool. The engine keeps using a model for a while after model_Delete (a
// physics shell is deactivated only after its visual is gone), so a deleted
// instance stays alive until the pool is cleared. The next request for the same
// name reuses it, which bounds the pool by the peak number of live instances.
template <typename Model>
class R5ModelPool
{
public:
    // Models that were never enrolled do not take part in pooling.
    void enroll(Model* model, std::string name)
    {
        instances_.emplace(model, Instance{std::move(name), false});
    }

    // Returns the instance of this name that was deleted first, or null.
    Model* reuse(const std::string& name)
    {
        const auto parked = parked_.find(name);
        if (parked == parked_.end())
            return nullptr;
        Model* model = parked->second.front();
        parked->second.pop_front();
        if (parked->second.empty())
            parked_.erase(parked);
        instances_.find(model)->second.parked = false;
        return model;
    }

    // Returns false when the model is not enrolled and must be destroyed.
    bool park(Model* model)
    {
        const auto instance = instances_.find(model);
        if (instance == instances_.end())
            return false;
        if (!instance->second.parked)
        {
            parked_[instance->second.name].push_back(model);
            instance->second.parked = true;
        }
        return true;
    }

    // For a model that is about to be destroyed.
    void forget(const Model* model) noexcept
    {
        const auto instance = instances_.find(model);
        if (instance == instances_.end())
            return;
        if (instance->second.parked)
        {
            const auto parked = parked_.find(instance->second.name);
            std::erase(parked->second, model);
            if (parked->second.empty())
                parked_.erase(parked);
        }
        instances_.erase(instance);
    }

    std::vector<Model*> parked_models() const
    {
        std::vector<Model*> models;
        for (const auto& [name, parked] : parked_)
            models.insert(models.end(), parked.begin(), parked.end());
        return models;
    }

    void clear() noexcept
    {
        instances_.clear();
        parked_.clear();
    }

private:
    struct Instance
    {
        std::string name;
        bool parked = false;
    };

    std::unordered_map<const Model*, Instance> instances_;
    std::unordered_map<std::string, std::deque<Model*>> parked_;
};
} // namespace xray::render::r5
