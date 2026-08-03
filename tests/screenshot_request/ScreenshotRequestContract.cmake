# Source-routing invariants complement the neutral queue behavior test. They
# deliberately do not claim to prove D3D11/GPU behavior; runtime smoke owns it.
file(READ "${XRAY_REPOSITORY_ROOT}/src/Layers/xrRender/r__screenshot.cpp" screenshot_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/Layers/xrRender/dxRenderDeviceRender.cpp" device_render_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/Layers/xrRenderPC_R4/R4ScreenshotCapture.cpp" capture_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/Layers/xrRenderPC_R4/R4ScreenshotCapture.h" capture_header)
file(READ "${XRAY_REPOSITORY_ROOT}/src/Layers/xrRenderPC_R5/R5RenderInterface.cpp" r5_render_interface_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/Device_destroy.cpp" engine_device_destroy_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/xrEngine/x_ray.cpp" engine_lifetime_source)
file(READ "${XRAY_REPOSITORY_ROOT}/src/Layers/xrRenderPC_R4/CMakeLists.txt" r4_cmake)
file(READ "${XRAY_REPOSITORY_ROOT}/src/Layers/xrRenderPC_R4/xrRender_R4.vcxproj" r4_project)
file(READ "${XRAY_REPOSITORY_ROOT}/src/Layers/xrRenderPC_R4/xrRender_R4.vcxproj.filters" r4_filters)

function(slice_between output source_variable start_marker end_marker description)
    set(source "${${source_variable}}")
    string(FIND "${source}" "${start_marker}" start_offset)
    if(start_offset EQUAL -1)
        message(FATAL_ERROR "Missing source section start: ${description}")
    endif()
    string(SUBSTRING "${source}" ${start_offset} -1 from_start)
    string(FIND "${from_start}" "${end_marker}" end_offset)
    if(end_offset EQUAL -1)
        message(FATAL_ERROR "Missing source section end: ${description}")
    endif()
    string(SUBSTRING "${from_start}" 0 ${end_offset} section)
    set(${output} "${section}" PARENT_SCOPE)
endfunction()

function(require_source source_variable needle description)
    string(FIND "${${source_variable}}" "${needle}" offset)
    if(offset EQUAL -1)
        message(FATAL_ERROR "Missing source invariant: ${description}")
    endif()
endfunction()

function(forbid_source source_variable needle description)
    string(FIND "${${source_variable}}" "${needle}" offset)
    if(NOT offset EQUAL -1)
        message(FATAL_ERROR "Forbidden source invariant: ${description}")
    endif()
endfunction()

function(forbid_regex source_variable pattern description)
    string(REGEX MATCH "${pattern}" matched "${${source_variable}}")
    if(NOT "${matched}" STREQUAL "")
        message(FATAL_ERROR "Forbidden source invariant: ${description}")
    endif()
endfunction()

function(require_regex source_variable pattern description)
    string(REGEX MATCH "${pattern}" matched "${${source_variable}}")
    if("${matched}" STREQUAL "")
        message(FATAL_ERROR "Missing source invariant: ${description}")
    endif()
endfunction()

function(require_order source_variable description)
    set(source "${${source_variable}}")
    set(previous -1)
    foreach(needle IN LISTS ARGN)
        string(FIND "${source}" "${needle}" offset)
        if(offset EQUAL -1 OR offset LESS_EQUAL previous)
            message(FATAL_ERROR "Missing or unordered source invariant: ${description}: ${needle}")
        endif()
        set(previous ${offset})
    endforeach()
endfunction()

function(require_count source_variable needle expected description)
    set(remaining "${${source_variable}}")
    set(count 0)
    while(TRUE)
        string(FIND "${remaining}" "${needle}" offset)
        if(offset EQUAL -1)
            break()
        endif()
        math(EXPR count "${count} + 1")
        string(LENGTH "${needle}" needle_length)
        math(EXPR after "${offset} + ${needle_length}")
        string(SUBSTRING "${remaining}" ${after} -1 remaining)
    endwhile()
    if(NOT count EQUAL expected)
        message(FATAL_ERROR "Invalid source count (${count}, expected ${expected}): ${description}")
    endif()
endfunction()

# R4's normal screenshot mode queues an owned request and returns. Other modes
# retain their existing switch-based D3DX paths.
slice_between(normal_route screenshot_source
    "if (mode == IRender_interface::SM_NORMAL)"
    "ID3DResource* pSrcTexture"
    "DX11 SM_NORMAL routing")
require_order(normal_route "normal mode queues before returning"
    "mode == IRender_interface::SM_NORMAL" "QueueScreenshot(" "return")
forbid_source(normal_route "D3DX" "normal mode performs synchronous D3DX encoding")
forbid_source(normal_route "ID3DBlob" "normal mode creates a temporary encoded payload")
require_count(screenshot_source "QueueScreenshot(" 1 "only the reviewed normal route queues screenshots")
foreach(mode IN ITEMS SM_FOR_GAMESAVE SM_FOR_MPSENDING SM_FOR_LEVELMAP SM_FOR_CUBEMAP)
    require_source(screenshot_source "case IRender_interface::${mode}:" "non-normal ${mode} switch path remains")
endforeach()
require_source(screenshot_source "D3DX11SaveTextureToMemory" "non-normal D3DX11 encoder path remains")

# Capture occurs after the frame-end/async work, immediately before the primary
# Present. Completion receives that exact Present HRESULT. The whole sequence is
# inside the guard that skips Present for second-viewport frames.
slice_between(end_method device_render_source
    "void dxRenderDeviceRender::End()"
    "void dxRenderDeviceRender::ResourcesDestroyNecessaryTextures()"
    "dxRenderDeviceRender::End")
require_order(end_method "frame-end capture/present order"
    "RCache.OnFrameEnd()" "DoAsyncScreenshot()"
    "if (!Device.m_SecondViewport.IsSVPFrame() && !Device.m_SecondViewport.isCamReady)"
    "PrepareScreenshotsForPresent()" "const HRESULT presentResult = HW.m_pSwapChain->Present("
    "CompleteScreenshotPresent(presentResult)")
require_count(end_method "PrepareScreenshotsForPresent()" 1
    "only the guarded primary Present branch prepares screenshots")
require_count(end_method "CompleteScreenshotPresent(presentResult)" 1
    "Present completion consumes the captured HRESULT exactly once")

# Readback validates dimensions/shape/format before allocation, copies before
# Present (via End above), drains one queue batch, then maps and packs rows only
# after successful Present. Encoding is cached by format before per-request IO.
require_order(capture_source "validated staging capture order"
    "source->GetDesc(&sourceDesc)" "if (!ValidateSource(sourceDesc, pixelFormat))"
    "HW.pDevice->CreateTexture2D(&stagingDesc" "HW.pContext->CopyResource(staging, source)"
    "stagedRequests_ = queue_.TakeAll()")
slice_between(validate_source capture_source
    "static bool ValidateSource(" "bool CopyMappedRows(" "source validation")
foreach(shape IN ITEMS "desc.Width == 0" "desc.Height == 0" "desc.MipLevels != 1"
        "desc.ArraySize != 1" "desc.SampleDesc.Count != 1")
    require_source(validate_source "${shape}" "capture validates source shape: ${shape}")
endforeach()
require_order(validate_source "overflow-safe pixel cap is enforced in source validation"
    "width > std::numeric_limits<std::size_t>::max() / height"
    "width * height > ImageCodecMaxPixelCount")
foreach(format IN ITEMS
        DXGI_FORMAT_R8G8B8A8_UNORM
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
        DXGI_FORMAT_B8G8R8A8_UNORM
        DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)
    require_count(validate_source "case ${format}:" 1
        "source validation contains exactly one reviewed format case: ${format}")
endforeach()

slice_between(prepare_capture capture_source
    "void Prepare()" "void Complete(" "screenshot staging preparation")
require_order(prepare_capture "staging descriptor is CPU-readable and unbound before allocation"
    "stagingDesc.Usage = D3D11_USAGE_STAGING"
    "stagingDesc.BindFlags = 0"
    "stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ"
    "stagingDesc.MiscFlags = 0"
    "HW.pDevice->CreateTexture2D(&stagingDesc")
slice_between(copied_source prepare_capture
    "HW.pContext->CopyResource(staging, source)"
    "Msg(\"[XRA-121] prepared" "copied source ownership transfer")
require_order(copied_source "copy, source release, and request ownership transfer stay ordered"
    "HW.pContext->CopyResource(staging, source)"
    "source->Release()"
    "stagedRequests_ = queue_.TakeAll()")

slice_between(copy_rows capture_source
    "bool CopyMappedRows(" "void EncodeAndWrite(" "mapped row packing")
require_order(copy_rows "mapped rows are validated before row-wise packing"
    "mapped.RowPitch < rowBytes"
    "packed.resize(rowBytes * height)"
    "source + row * mapped.RowPitch")
require_order(capture_source "post-Present readback order"
    "void Complete(HRESULT presentResult)" "if (FAILED(presentResult))"
    "HW.pContext->Map(stagedTexture_" "CopyMappedRows(mapped, packed)"
    "HW.pContext->Unmap(stagedTexture_" "EncodeAndWrite(packed)")
require_order(capture_source "encode cache precedes successful per-request writes"
    "std::array<CachedEncoding, 3> encodings{}" "if (!cached.attempted)"
    "xray::image::EncodeImage(image, outputFormat)" "encoded.error != xray::image::EncodeError::None"
    "IWriter* writer = FS.w_open(")
require_count(capture_source "queue_.TakeAll()" 1 "one staging operation drains one pending batch")
require_count(capture_source "CopyResource(staging, source)" 1 "one GPU copy serves a pending batch")
require_count(capture_source "xray::image::EncodeImage(" 1
    "one cached codec call site serves all requests of each distinct format")
forbid_source(capture_source "queue_.Enqueue(request" "failed staged requests are requeued")
forbid_source(capture_source "stagedRequests_.push_back" "failed staged requests are retried")
require_source(capture_source "RetirePending(" "pre-staging failures retire pending requests")
require_source(capture_source "ClearStaged();" "Present/map/encode lifecycle retires staged requests")
slice_between(retire_pending capture_source
    "void RetirePending(" "void ClearStaged()" "pending request retirement")
require_source(retire_pending "queue_.DiscardAll()" "pre-staging failure discards rather than retries requests")
slice_between(clear_staged capture_source
    "void ClearStaged()" "ScreenshotRequestQueue queue_" "staged request cleanup")
require_order(clear_staged "staged cleanup releases ownership before clearing metadata"
    "stagedTexture_->Release()" "stagedTexture_ = nullptr"
    "stagedRequests_.clear()" "stagedDesc_ = {}")

# Screenshot capture has an explicit lifetime. In particular, it must not be a
# function-local static: such an object's CRT destructor runs after xrCore has
# already torn down allocator/logging synchronization. Only QueueScreenshot may
# lazily allocate it; frame and device lifecycle observers remain passive.
set(capture_source_normalized "${capture_source}")
string(REGEX REPLACE "[ \t\r\n]+" " " capture_source_normalized "${capture_source_normalized}")
forbid_source(capture_source_normalized "static ScreenshotCapture"
    "capture has a function-local static lifetime")
forbid_regex(capture_source_normalized
    "~ScreenshotCapture[ ]*\\([^)]*\\)[^{]*\\{[^}]*Discard[ ]*\\("
    "capture destructor performs implicit/logging discard shutdown")
forbid_regex(capture_source_normalized
    "~ScreenshotCapture[ ]*\\([^)]*\\)[^{]*\\{[^}]*Msg[ ]*\\("
    "capture destructor logs after explicit engine shutdown")

require_count(capture_header "ShutdownScreenshots" 1
    "capture interface declares explicit shutdown exactly once")
slice_between(shutdown_declaration capture_header
    "void ShutdownScreenshots" "} // namespace xray::render::r4" "ShutdownScreenshots declaration")
require_source(shutdown_declaration "const char* reason" "explicit shutdown accepts a reason")
require_source(shutdown_declaration ";" "explicit shutdown is declared in the capture interface")
require_count(capture_source "ShutdownScreenshots" 1
    "capture implementation defines explicit shutdown exactly once")

slice_between(capture_accessor capture_source
    "ScreenshotCapture* Capture()" "} // namespace" "capture accessor")
require_source(capture_accessor "return capture;" "capture accessor only observes existing state")
forbid_source(capture_accessor "xr_new<" "capture accessor lazily allocates state")
forbid_source(capture_accessor "new ScreenshotCapture" "capture accessor creates state")
forbid_source(capture_accessor "static " "capture accessor owns static storage")

slice_between(capture_storage capture_source
    "ScreenshotCapture* capture" "ScreenshotCapture* Capture()" "capture owner storage")
require_source(capture_storage "= nullptr;" "namespace-scope capture owner starts null")
require_count(capture_source "ScreenshotCapture* capture" 1
    "capture has one namespace-scope nullable raw-pointer owner")
require_regex(capture_source
    "\nScreenshotCapture\\* capture[ \t]*=[ \t]*nullptr"
    "capture owner is a namespace-scope nullable pointer rather than class or function storage")
forbid_source(capture_source_normalized "unique_ptr<ScreenshotCapture>"
    "capture has a second smart-pointer owner")
forbid_source(capture_source_normalized "optional<ScreenshotCapture>"
    "capture has optional static nontrivial storage")

slice_between(queue_entry capture_source
    "void QueueScreenshot(" "void PrepareScreenshotsForPresent()" "QueueScreenshot entry point")
require_order(queue_entry "QueueScreenshot alone performs lazy allocation before queueing"
    "if (!capture)" "capture = xr_new<ScreenshotCapture>()" "capture->Queue(")
require_count(capture_source "xr_new<ScreenshotCapture>()" 1
    "capture has one reviewed lazy-allocation site")

slice_between(prepare_entry capture_source
    "void PrepareScreenshotsForPresent()" "void CompleteScreenshotPresent(" "PrepareScreenshotsForPresent entry point")
slice_between(complete_entry capture_source
    "void CompleteScreenshotPresent(" "void DiscardScreenshots(" "CompleteScreenshotPresent entry point")
slice_between(discard_entry capture_source
    "void DiscardScreenshots(" "void ShutdownScreenshots(" "DiscardScreenshots entry point")
foreach(passive_entry IN ITEMS prepare_entry complete_entry discard_entry)
    forbid_source(${passive_entry} "xr_new<" "passive screenshot lifecycle entry point allocates capture state")
    forbid_source(${passive_entry} "new ScreenshotCapture" "passive screenshot lifecycle entry point creates capture state")
endforeach()

slice_between(shutdown_entry capture_source
    "void ShutdownScreenshots(" "} // namespace xray::render::r4" "ShutdownScreenshots entry point")
require_order(shutdown_entry "shutdown is null-safe and discards before deleting/nulling capture state"
    "if (ScreenshotCapture* activeCapture = Capture())"
    "activeCapture->Discard(reason)"
    "xr_delete(capture)")
require_count(capture_source "xr_delete(capture)" 1
    "explicit shutdown is the sole capture deletion/nulling site")

# Device destruction may discard work while keeping the capture coordinator,
# but final hardware teardown must explicitly destroy it before resources and
# D3D hardware. Reset continues to retire pending/staged requests in place.
slice_between(device_destroy_hook device_render_source
    "void dxRenderDeviceRender::OnDeviceDestroy" "void dxRenderDeviceRender::ValidateHW" "OnDeviceDestroy cleanup hook")
require_source(device_destroy_hook "DiscardScreenshots(" "device destruction discards screenshot work")

slice_between(destroy_hw_hook device_render_source
    "void dxRenderDeviceRender::DestroyHW" "void dxRenderDeviceRender::Reset" "DestroyHW cleanup hook")
require_order(destroy_hw_hook "hardware teardown shuts down screenshots before renderer resources and D3D hardware"
    "ShutdownScreenshots(" "xr_delete(Resources)" "HW.DestroyDevice()")
forbid_source(destroy_hw_hook "DiscardScreenshots(" "final hardware teardown only discards without deleting capture state")

slice_between(reset_hook device_render_source
    "void dxRenderDeviceRender::Reset" "void dxRenderDeviceRender::SetupStates" "Reset cleanup hook")
require_source(reset_hook "DiscardScreenshots(" "device reset retains screenshot discard")

# Trace the engine teardown boundary across its call chain: Startup destroys the
# engine, destroyEngine destroys Device, Device::Destroy invokes renderer
# DestroyHW, and the enclosing startup call returns before Core teardown.
slice_between(startup_function engine_lifetime_source
    "void Startup()" "static INT_PTR CALLBACK logDlgProc" "Startup lifetime")
require_source(startup_function "destroyEngine();" "Startup destroys the engine before returning")
slice_between(destroy_engine_function engine_lifetime_source
    "void destroyEngine()" "void execUserScript()" "destroyEngine lifetime")
require_source(destroy_engine_function "Device.Destroy();" "destroyEngine destroys the render device")
slice_between(device_destroy_function engine_device_destroy_source
    "void CRenderDevice::Destroy(void)" "void CRenderDevice::Reset" "CRenderDevice destruction")
require_source(device_destroy_function "m_pRender->DestroyHW();"
    "render-device destruction invokes the screenshot shutdown-bearing DestroyHW")
slice_between(core_lifetime engine_lifetime_source
    "Engine.External.Initialize();" "// check for need to execute something external" "engine/core shutdown order")
require_order(core_lifetime "engine startup and device teardown complete before Core teardown"
    "Startup()" "Core._destroy()")

# Build-system parity: queue/capture sources are unique, the queue opts out of
# R4 PCH, and both build systems carry the codec dependency exactly once.
slice_between(r4_links r4_cmake
    "target_link_libraries(xrRender_R4" "\n)" "R4 CMake link interface")
require_order(r4_links "CMake links xrImageCodec in the private block"
    "PUBLIC" "PRIVATE" "xrImageCodec")
require_count(r4_links "xrImageCodec" 1 "CMake links xrImageCodec once")
require_source(r4_cmake "ScreenshotRequestQueue.cpp" "CMake configures the neutral queue source")
require_source(r4_cmake "SKIP_PRECOMPILE_HEADERS ON" "CMake disables R4 PCH for the neutral queue")
require_count(r4_project "R4ScreenshotCapture.cpp" 1 "VS project contains one R4 capture source")
require_count(r4_project "R4ScreenshotCapture.h" 1 "VS project contains one R4 capture header")
require_count(r4_project "ScreenshotRequestQueue.cpp" 1 "VS project contains one neutral queue source")
require_count(r4_project "ScreenshotRequestQueue.h" 1 "VS project contains one neutral queue header")
require_count(r4_project "xrImageCodec\\xrImageCodec.vcxproj" 1 "VS project contains one codec project reference")
require_count(r4_filters "R4ScreenshotCapture.cpp" 1 "VS filters contain one R4 capture source")
require_count(r4_filters "R4ScreenshotCapture.h" 1 "VS filters contain one R4 capture header")
require_count(r4_filters "ScreenshotRequestQueue.cpp" 1 "VS filters contain one neutral queue source")
require_count(r4_filters "ScreenshotRequestQueue.h" 1 "VS filters contain one neutral queue header")

# R5 has no DDS/BC1 encoder yet. A save-game thumbnail request must therefore
# retire without entering the fatal unsupported-mode path or writing PNG bytes
# under the caller-provided .dds name.
slice_between(r5_gamesave_route r5_render_interface_source
    "void R5RenderInterface::ScreenshotImpl" "string64 timestamp_buffer"
    "R5 ScreenshotImpl game-save routing")
require_order(r5_gamesave_route "R5 retires game-save thumbnails before generic rejection"
    "mode == SM_FOR_GAMESAVE && !writer"
    "R5 game-save thumbnail skipped"
    "return"
    "mode != SM_NORMAL || writer"
    "unsupported(\"this screenshot mode\")")
forbid_source(r5_gamesave_route "queue_screenshot("
    "R5 writes PNG screenshot data to a game-save DDS path")
