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

bool desktop_exit_is_immediate_and_distinct()
{
    xray::engine::QuitLifecycle lifecycle;

    return expect(lifecycle.TryDesktopExit(), "the first desktop-exit request succeeds") &&
        expect(lifecycle.IsDesktopExit(), "desktop exit is observable") &&
        expect(lifecycle.IsComplete(), "desktop exit completes the frame loop immediately") &&
        expect(!lifecycle.TryDesktopExit(), "a duplicate desktop-exit request is rejected") &&
        expect(!lifecycle.TryRequest(), "desktop exit cannot become an orderly quit") &&
        expect(lifecycle.Complete(), "completion can seal a desktop exit") &&
        expect(!lifecycle.IsDesktopExit(), "sealed desktop exit is no longer pending") &&
        expect(lifecycle.IsComplete(), "sealed desktop exit remains complete");
}
} // namespace

int main()
{
    if (!request_then_complete_is_idempotent())
        return 1;
    if (!direct_completion_is_idempotent())
        return 1;
    if (!desktop_exit_is_immediate_and_distinct())
        return 1;
    return 0;
}
