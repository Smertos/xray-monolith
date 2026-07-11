#include "QuitLifecycle.h"

#include <cstdio>

namespace
{
bool expect(bool condition, const char* description)
{
    if (condition)
        return true;

    std::fprintf(stderr, "FAILED: %s\n", description);
    return false;
}

bool request_then_complete_is_idempotent()
{
    xray::engine::QuitLifecycle lifecycle;

    return expect(!lifecycle.IsComplete(), "a new lifecycle is not complete") &&
        expect(lifecycle.TryRequest(), "the first request succeeds") &&
        expect(!lifecycle.TryRequest(), "a duplicate request is rejected") &&
        expect(!lifecycle.IsComplete(), "a request alone does not complete shutdown") &&
        expect(lifecycle.Complete(), "the first completion succeeds") &&
        expect(!lifecycle.Complete(), "a duplicate completion is rejected") &&
        expect(lifecycle.IsComplete(), "completion is observable") &&
        expect(!lifecycle.TryRequest(), "a request after completion is rejected");
}

bool direct_completion_is_idempotent()
{
    xray::engine::QuitLifecycle lifecycle;

    return expect(lifecycle.Complete(), "completion may transition directly from running") &&
        expect(lifecycle.IsComplete(), "direct completion is observable") &&
        expect(!lifecycle.Complete(), "direct completion remains idempotent") &&
        expect(!lifecycle.TryRequest(), "a completed lifecycle cannot be requested");
}
} // namespace

int main()
{
    if (!request_then_complete_is_idempotent())
        return 1;
    if (!direct_completion_is_idempotent())
        return 1;
    return 0;
}
