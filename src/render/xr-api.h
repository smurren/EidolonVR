#pragma once
#define XR_NO_PROTOTYPES
#define XR_USE_GRAPHICS_API_D3D12
#define XR_USE_PLATFORM_WIN32
#include "openxr/openxr.h"
#include "openxr/openxr_platform.h"
#include <algorithm>
#include <array>
#include <vector>
static_assert(sizeof(void*)==4 && XR_VERSION_PATCH(XR_CURRENT_API_VERSION)==65);
#define XR_GLOBALS(X) X(EnumerateInstanceExtensionProperties) X(CreateInstance)
#define XR_CALLS(X) X(DestroyInstance) X(GetSystem) X(GetSystemProperties) X(GetD3D12GraphicsRequirementsKHR) \
    X(EnumerateViewConfigurationViews) X(EnumerateEnvironmentBlendModes) X(CreateSession) X(DestroySession) \
    X(CreateReferenceSpace) X(DestroySpace) X(EnumerateSwapchainFormats) X(CreateSwapchain) X(DestroySwapchain) \
    X(EnumerateSwapchainImages) X(PollEvent) X(BeginSession) X(RequestExitSession) X(EndSession) \
    X(WaitFrame) X(BeginFrame) X(LocateViews) X(AcquireSwapchainImage) X(WaitSwapchainImage) \
    X(ReleaseSwapchainImage) X(EndFrame) X(ConvertTimeToWin32PerformanceCounterKHR)
namespace trial {
constexpr auto stereo=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr auto format=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
constexpr XrSwapchainUsageFlags usage=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
constexpr XrViewStateFlags trackedMask=XR_VIEW_STATE_POSITION_VALID_BIT|XR_VIEW_STATE_ORIENTATION_VALID_BIT|
    XR_VIEW_STATE_POSITION_TRACKED_BIT|XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
inline XrPosef identity(){return {{0,0,0,1},{0,0,0}};}
using Views=std::array<XrView,2>;
struct Sample {
    uint32_t sequence=0;
    XrTime predicted=0;
    Views views{};
};
}
