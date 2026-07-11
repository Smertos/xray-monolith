#pragma once

#include "../xrRender/ScreenshotRequestQueue.h"

#include <cstdint>

namespace xray::render::r4
{
void QueueScreenshot(
    std::uint64_t frame, ScreenshotFormat format, const char* collisionDomain, const char* filename);
void PrepareScreenshotsForPresent();
void CompleteScreenshotPresent(long presentResult);
void DiscardScreenshots(const char* reason);
void ShutdownScreenshots(const char* reason);
} // namespace xray::render::r4
