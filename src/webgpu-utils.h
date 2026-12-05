#pragma once

#include "core/Result.h"
#include "core/String.h"
#include "core/StringView.h"

#include <webgpu/webgpu.h>

#include <cstddef>

namespace HB
{

// WebGPU strings are a pointer + length (WGPUStringView). A length of
// WGPU_STRLEN means the string is null-terminated.
CStringView ToCStringView(WGPUStringView view);

// Makes a WGPUStringView from a string literal, with its length known at
// compile time. Only use it with literals: for a char buffer, N is the size of
// the buffer rather than the length of the text it holds.
template <size_t N>
constexpr WGPUStringView ToWGPUStringView(char const (&str)[N])
{
	return { str, N - 1 }; // N includes the null terminator, the length must not
}

/**
 * Utility function to get a WebGPU adapter, so that
 *     WGPUAdapter adapter = RequestAdapterSync(instance, options);
 * is roughly equivalent to
 *     const adapter = await navigator.gpu.requestAdapter(options);
 */
WGPUAdapter RequestAdapterSync(WGPUInstance instance, WGPURequestAdapterOptions const* options);

/**
 * Utility function to get a WebGPU device, so that
 *     WGPUDevice device = RequestDeviceSync(instance, adapter, options);
 * is roughly equivalent to
 *     const device = await adapter.requestDevice(descriptor);
 * It is very similar to requestAdapter. The instance is needed to wait for the
 * request to complete.
 */
WGPUDevice RequestDeviceSync(WGPUInstance instance, WGPUAdapter adapter, WGPUDeviceDescriptor const* descriptor);

/**
 * Pop the device's innermost error scope (from wgpuDevicePushErrorScope) and
 * wait for its result. Returns the message of the error the scope caught, or
 * Ok if it caught none. Failing to pop the scope is also returned as an error.
 *
 * WebGPU objects whose creation fails are not null but invalid, so an error
 * scope is how to find out that creating one failed.
 */
TResult<void, CString> PopErrorScopeSync(WGPUInstance instance, WGPUDevice device);

// Print the limits, features and properties of an adapter
void InspectAdapter(WGPUAdapter adapter);

// Print the features and limits of a device
void InspectDevice(WGPUDevice device);

} // namespace HB
