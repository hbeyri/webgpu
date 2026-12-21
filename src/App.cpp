#include "App.h"

#include "webgpu-utils.h"

#include <webgpu/webgpu.h>
#include <GLFW/glfw3.h>
#include <glfw3webgpu.h>

#include <iostream>

namespace HB
{

namespace App::Internals
{

// WGSL source of the triangle's shaders. The vertex shader has no vertex
// buffer: it picks a hard-coded position from the index of the vertex.
constexpr char ShaderSource[] = R"(
@vertex
fn vs_main(@builtin(vertex_index) in_vertex_index: u32) -> @builtin(position) vec4f {
	var p = vec2f(0.0, 0.0);
	if (in_vertex_index == 0u) {
		p = vec2f(-0.5, -0.5);
	} else if (in_vertex_index == 1u) {
		p = vec2f(0.5, -0.5);
	} else {
		p = vec2f(0.0, 0.5);
	}
	return vec4f(p, 0.0, 1.0);
}

@fragment
fn fs_main() -> @location(0) vec4f {
	return vec4f(0.0, 0.4, 1.0, 1.0);
}
)";

} // namespace App::Internals

using App::Internals::ShaderSource;

TResult<void, CString> CApp::Initialize()
{
	if (!glfwInit())
	{
		return ResultErr("Could not initialize GLFW!");
	}

	// Create the window
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API); // <-- extra info for glfwCreateWindow
	glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
	m_Window = glfwCreateWindow(640, 480, "Learn WebGPU", nullptr, nullptr);

	if (!m_Window)
	{
		Terminate();
		return ResultErr("Could not open window!");
	}

	// We create a descriptor
	WGPUInstanceDescriptor desc = {};
	desc.nextInChain = nullptr;
	// Needed so wgpuInstanceWaitAny can wait with a timeout (used in RequestAdapterSync)
	WGPUInstanceFeatureName requiredFeatures[] = { WGPUInstanceFeatureName_TimedWaitAny };
	desc.requiredFeatureCount = 1;
	desc.requiredFeatures = requiredFeatures;

	// We create the instance using this descriptor
	m_Instance = wgpuCreateInstance(&desc);

	// We can check whether there is actually an instance created
	if (!m_Instance)
	{
		Terminate();
		return ResultErr("Could not initialize WebGPU!");
	}

	// Display the object (WGPUInstance is a simple pointer, it may be
	// copied around without worrying about its size).
	std::cout << "WGPU instance: " << m_Instance << std::endl;

	std::cout << "Creating surface..." << std::endl;
	m_Surface = glfwCreateWindowWGPUSurface(m_Instance, m_Window);
	if (!m_Surface)
	{
		Terminate();
		return ResultErr("Could not create a WebGPU surface!");
	}

	std::cout << "Requesting adapter..." << std::endl;
	WGPURequestAdapterOptions adapterOpts = {};
	adapterOpts.nextInChain = nullptr;
	adapterOpts.compatibleSurface = m_Surface;
	WGPUAdapter adapter = RequestAdapterSync(m_Instance, &adapterOpts);

	// The request can fail (e.g. no supported GPU), in which case adapter is null
	if (!adapter)
	{
		Terminate();
		return ResultErr("Could not get a WebGPU adapter!");
	}
	std::cout << "Got adapter: " << adapter << std::endl;

	// Display some information about the adapter
	InspectAdapter(adapter);

	std::cout << "Requesting device..." << std::endl;

	WGPULimits requiredLimits = GetRequiredLimits(adapter);

	WGPUDeviceDescriptor deviceDesc = {};
	deviceDesc.nextInChain = nullptr;
	deviceDesc.label = ToWGPUStringView("My Device"); // anything works here, that's your call
	deviceDesc.requiredFeatureCount = 0; // we do not require any specific feature
	deviceDesc.requiredLimits = &requiredLimits;
	deviceDesc.defaultQueue.nextInChain = nullptr;
	deviceDesc.defaultQueue.label = ToWGPUStringView("The default queue");
	// Called when the device stops being usable, which includes releasing it at
	// the end of the program. AllowSpontaneous lets it run whenever that happens,
	// since nothing is waiting on a device loss with wgpuInstanceWaitAny.
	deviceDesc.deviceLostCallbackInfo.nextInChain = nullptr;
	deviceDesc.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
	deviceDesc.deviceLostCallbackInfo.callback = [](WGPUDevice const* /* device */, WGPUDeviceLostReason reason, WGPUStringView message, void* /* pUserData1 */, void* /* pUserData2 */)
		{
			std::cout << "Device lost: reason 0x" << std::hex << reason << std::dec << " (" << ToCStringView(message) << ")" << std::endl;
		};
	// Called for any error that is not caught by an error scope, for example a
	// validation error. It must be set here: the device has no setter for it.
	deviceDesc.uncapturedErrorCallbackInfo.nextInChain = nullptr;
	deviceDesc.uncapturedErrorCallbackInfo.callback = [](WGPUDevice const* /* device */, WGPUErrorType type, WGPUStringView message, void* /* pUserData1 */, void* /* pUserData2 */)
		{
			std::cout << "Uncaptured device error: type 0x" << std::hex << type << std::dec << " (" << ToCStringView(message) << ")" << std::endl;
		};
#ifdef WEBGPU_BACKEND_DAWN
	// By default, errors from command encoders are held back until
	// wgpuCommandEncoderFinish. This reports them from the call that caused them,
	// so the failing call is on the stack in the uncaptured error callback.
	char const* enabledToggles[] = { "enable_immediate_error_handling" };
	WGPUDawnTogglesDescriptor toggles = {};
	toggles.chain.next = nullptr;
	toggles.chain.sType = WGPUSType_DawnTogglesDescriptor;
	toggles.enabledToggleCount = 1;
	toggles.enabledToggles = enabledToggles;
	deviceDesc.nextInChain = &toggles.chain;
#endif // WEBGPU_BACKEND_DAWN

	m_Device = RequestDeviceSync(m_Instance, adapter, &deviceDesc);

	// The request can fail (e.g. a required limit is too high), in which case device is null
	if (!m_Device)
	{
		wgpuAdapterRelease(adapter);
		Terminate();
		return ResultErr("Could not get a WebGPU device!");
	}
	std::cout << "Got device: " << m_Device << std::endl;

	// The surface's preferred format is the first one in its capabilities. This
	// needs the adapter, so it is queried before the adapter is released.
	WGPUSurfaceCapabilities capabilities = {};
	if (wgpuSurfaceGetCapabilities(m_Surface, adapter, &capabilities) != WGPUStatus_Success || capabilities.formatCount == 0)
	{
		wgpuSurfaceCapabilitiesFreeMembers(capabilities);
		wgpuAdapterRelease(adapter);
		Terminate();
		return ResultErr("Could not get the surface capabilities!");
	}
	WGPUTextureFormat surfaceFormat = capabilities.formats[0];
	wgpuSurfaceCapabilitiesFreeMembers(capabilities);

	// we have our device, now we can release the adapter
	wgpuAdapterRelease(adapter);

	// Display information about the device
	InspectDevice(m_Device);

	// The queue is how we send work to the GPU. This call adds a reference, so
	// the queue must be released even though it belongs to the device.
	m_Queue = wgpuDeviceGetQueue(m_Device);

	// Configuration of the textures created for the underlying swap chain
	m_SurfaceConfig = {};
	m_SurfaceConfig.nextInChain = nullptr;
	m_SurfaceConfig.usage = WGPUTextureUsage_RenderAttachment;
	m_SurfaceConfig.format = surfaceFormat;
	// And we do not need any particular view format:
	m_SurfaceConfig.viewFormatCount = 0;
	m_SurfaceConfig.viewFormats = nullptr;
	m_SurfaceConfig.device = m_Device;
	m_SurfaceConfig.presentMode = WGPUPresentMode_Fifo;
	m_SurfaceConfig.alphaMode = WGPUCompositeAlphaMode_Auto;

	// If this cannot configure yet (window minimized), GetNextSurfaceViewData()
	// tries again each frame.
	ConfigureSurface();

	auto pipelineResult = InitializePipeline();
	if (pipelineResult.IsErr())
	{
		std::cout << "Render pipeline error: " << pipelineResult.GetError().GetView() << std::endl;
		Terminate();
		return ResultErr("Could not create the render pipeline!");
	}

	return ResultOk();
}

TResult<void, CString> CApp::InitializePipeline()
{
	// A failed creation returns an invalid object rather than null, so errors
	// (such as a WGSL compilation error) are caught with an error scope instead
	wgpuDevicePushErrorScope(m_Device, WGPUErrorFilter_Validation);

	// The WGSL source is given through a chained struct, since a shader module
	// can also be created from other kinds of source on some backends
	WGPUShaderSourceWGSL shaderCodeDesc = {};
	shaderCodeDesc.chain.next = nullptr;
	shaderCodeDesc.chain.sType = WGPUSType_ShaderSourceWGSL;
	shaderCodeDesc.code = ToWGPUStringView(ShaderSource);

	WGPUShaderModuleDescriptor shaderDesc = {};
	// Must point to the WGSL source, not be null
	shaderDesc.nextInChain = &shaderCodeDesc.chain;
	shaderDesc.label = ToWGPUStringView("Triangle shader");
	WGPUShaderModule shaderModule = wgpuDeviceCreateShaderModule(m_Device, &shaderDesc);

	WGPURenderPipelineDescriptor pipelineDesc = {};
	pipelineDesc.nextInChain = nullptr;
	pipelineDesc.label = ToWGPUStringView("Triangle pipeline");

	// Vertex stage. There is no vertex buffer: the positions are in the shader.
	pipelineDesc.vertex.nextInChain = nullptr;
	pipelineDesc.vertex.module = shaderModule;
	pipelineDesc.vertex.entryPoint = ToWGPUStringView("vs_main");
	pipelineDesc.vertex.constantCount = 0;
	pipelineDesc.vertex.constants = nullptr;
	pipelineDesc.vertex.bufferCount = 0;
	pipelineDesc.vertex.buffers = nullptr;

	// Each group of 3 vertices is a separate triangle
	pipelineDesc.primitive.nextInChain = nullptr;
	pipelineDesc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
	// Only used with strip topologies and index buffers
	pipelineDesc.primitive.stripIndexFormat = WGPUIndexFormat_Undefined;
	// A triangle whose vertices go counter-clockwise on screen faces the camera
	pipelineDesc.primitive.frontFace = WGPUFrontFace_CCW;
	// Draw both faces of each triangle. Culling one face is a later
	// optimization, once the geometry is known to be oriented correctly.
	pipelineDesc.primitive.cullMode = WGPUCullMode_None;
	pipelineDesc.primitive.unclippedDepth = false;

	// How the fragment's color is mixed with what is already in the target:
	// the usual alpha blending for the color, and the target's alpha is kept
	WGPUBlendState blendState = {};
	blendState.color.srcFactor = WGPUBlendFactor_SrcAlpha;
	blendState.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
	blendState.color.operation = WGPUBlendOperation_Add;
	blendState.alpha.srcFactor = WGPUBlendFactor_Zero;
	blendState.alpha.dstFactor = WGPUBlendFactor_One;
	blendState.alpha.operation = WGPUBlendOperation_Add;

	// The one color output of the fragment shader, @location(0), goes to the
	// surface texture, so its format must match the surface's
	WGPUColorTargetState colorTarget = {};
	colorTarget.nextInChain = nullptr;
	colorTarget.format = m_SurfaceConfig.format;
	colorTarget.blend = &blendState;
	colorTarget.writeMask = WGPUColorWriteMask_All;

	WGPUFragmentState fragmentState = {};
	fragmentState.nextInChain = nullptr;
	fragmentState.module = shaderModule;
	fragmentState.entryPoint = ToWGPUStringView("fs_main");
	fragmentState.constantCount = 0;
	fragmentState.constants = nullptr;
	fragmentState.targetCount = 1;
	fragmentState.targets = &colorTarget;
	pipelineDesc.fragment = &fragmentState;

	// No depth buffer yet
	pipelineDesc.depthStencil = nullptr;

	// One sample per pixel (no multisampling), and every sample is used
	pipelineDesc.multisample.nextInChain = nullptr;
	pipelineDesc.multisample.count = 1;
	pipelineDesc.multisample.mask = ~0u;
	pipelineDesc.multisample.alphaToCoverageEnabled = false;

	// The shaders use no resources (buffers, textures) yet, so the layout can
	// be left for the backend to work out from them
	pipelineDesc.layout = nullptr;

	m_Pipeline = wgpuDeviceCreateRenderPipeline(m_Device, &pipelineDesc);

	// The pipeline holds what it needs from the shader module
	wgpuShaderModuleRelease(shaderModule);

	return PopErrorScopeSync(m_Instance, m_Device);
}

void CApp::ConfigureSurface()
{
	if (!m_Surface)
		return;

	// The surface size is in pixels, which is larger than the window size in
	// screen coordinates on high-DPI displays such as Retina.
	int width = 0;
	int height = 0;
	glfwGetFramebufferSize(m_Window, &width, &height);

	// A minimized window has an empty framebuffer, which cannot be configured
	if (width <= 0 || height <= 0)
		return;

	m_SurfaceConfig.width = static_cast<uint32_t>(width);
	m_SurfaceConfig.height = static_cast<uint32_t>(height);
	wgpuSurfaceConfigure(m_Surface, &m_SurfaceConfig);
	m_SurfaceConfigured = true;
}

void CApp::ReleaseSurface()
{
	if (!m_Surface)
		return;

	// Unconfiguring a surface that was never configured is a validation error
	if (m_SurfaceConfigured)
	{
		wgpuSurfaceUnconfigure(m_Surface);
		m_SurfaceConfigured = false;
	}
	wgpuSurfaceRelease(m_Surface);
	m_Surface = nullptr;
}

TPair<WGPUSurfaceTexture, WGPUTextureView> CApp::GetNextSurfaceViewData()
{
	// The surface is missing after it was lost, and unconfigured if configuring
	// failed earlier (window minimized). Both are retried here, once per frame.
	if (!m_Surface)
		m_Surface = glfwCreateWindowWGPUSurface(m_Instance, m_Window);
	if (!m_SurfaceConfigured)
		ConfigureSurface();
	if (!m_SurfaceConfigured)
		return { {}, nullptr };

	// Zero-initialized because nextInChain is read as an input chain
	WGPUSurfaceTexture surfaceTexture = {};
	wgpuSurfaceGetCurrentTexture(m_Surface, &surfaceTexture);
	if (surfaceTexture.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal
		&& surfaceTexture.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal)
	{
		// Nothing to draw into this frame. A backend may still return a texture,
		// so release it rather than leak it.
		if (surfaceTexture.texture)
		{
			wgpuTextureRelease(surfaceTexture.texture);
			surfaceTexture.texture = nullptr;
		}

		if (surfaceTexture.status == WGPUSurfaceGetCurrentTextureStatus_Outdated)
		{
			// The surface no longer matches the window and keeps reporting
			// Outdated until it is configured again
			ConfigureSurface();
		}
		else if (surfaceTexture.status == WGPUSurfaceGetCurrentTextureStatus_Lost)
		{
			// A lost surface cannot be used again. It is created anew at the
			// start of the next frame.
			ReleaseSurface();
		}
		// Timeout and Error are left to the next frame to try again

		return { surfaceTexture, nullptr };
	}
	// Zero-initialized so fields not set below (such as usage) get their defaults
	WGPUTextureViewDescriptor viewDescriptor = {};
	viewDescriptor.nextInChain = nullptr;
	viewDescriptor.label = ToWGPUStringView("Surface texture view");
	viewDescriptor.format = wgpuTextureGetFormat(surfaceTexture.texture);
	viewDescriptor.dimension = WGPUTextureViewDimension_2D;
	viewDescriptor.baseMipLevel = 0;
	viewDescriptor.mipLevelCount = 1;
	viewDescriptor.baseArrayLayer = 0;
	viewDescriptor.arrayLayerCount = 1;
	viewDescriptor.aspect = WGPUTextureAspect_All;
	WGPUTextureView targetView = wgpuTextureCreateView(surfaceTexture.texture, &viewDescriptor);

	#ifndef WEBGPU_BACKEND_WGPU
		// We no longer need the texture, only its view
		// (NB: with wgpu-native, surface textures must be release after the call to wgpuSurfacePresent)
		wgpuTextureRelease(surfaceTexture.texture);
	#endif // WEBGPU_BACKEND_WGPU

	return { surfaceTexture, targetView };
}

void CApp::Terminate()
{
	// Each handle is reset to null after release, so this works after a
	// partial Initialize() and does nothing when called a second time.
	if (m_Pipeline)
	{
		wgpuRenderPipelineRelease(m_Pipeline);
		m_Pipeline = nullptr;
	}

	if (m_Queue)
	{
		wgpuQueueRelease(m_Queue);
		m_Queue = nullptr;
	}

	ReleaseSurface();

	if (m_Device)
	{
		wgpuDeviceRelease(m_Device);
		m_Device = nullptr;
	}

	// Released after the device, since waiting on asynchronous work needs the instance
	if (m_Instance)
	{
		wgpuInstanceRelease(m_Instance);
		m_Instance = nullptr;
	}

	if (m_Window)
	{
		glfwDestroyWindow(m_Window);
		m_Window = nullptr;
	}

	// Safe to call even if glfwInit() failed
	glfwTerminate();
}

void CApp::MainLoop()
{
	// Get the next target texture view
	auto [surfaceTexture, targetView] = GetNextSurfaceViewData();

	// Without a view, this frame is skipped, but events are still handled
	// below so the window can be closed.
	if (targetView)
	{
		// The encoder records this frame's commands on the CPU side
		WGPUCommandEncoderDescriptor encoderDesc = {};
		encoderDesc.nextInChain = nullptr;
		encoderDesc.label = ToWGPUStringView("My command encoder");
		WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(m_Device, &encoderDesc);

		// The render pass draws into the surface texture. Its load op clears
		// the texture to a single color before the triangle is drawn over it.
		WGPURenderPassColorAttachment renderPassColorAttachment = {};
		renderPassColorAttachment.nextInChain = nullptr;
		renderPassColorAttachment.view = targetView;
		// Only used with multisampling
		renderPassColorAttachment.resolveTarget = nullptr;
		renderPassColorAttachment.loadOp = WGPULoadOp_Clear;
		renderPassColorAttachment.storeOp = WGPUStoreOp_Store;
		renderPassColorAttachment.clearValue = WGPUColor{ 0.9, 0.1, 0.2, 1.0 };
#ifndef WEBGPU_BACKEND_WGPU
		// Only meaningful for 3D textures. wgpu-native does not support it yet.
		renderPassColorAttachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
#endif // WEBGPU_BACKEND_WGPU

		WGPURenderPassDescriptor renderPassDesc = {};
		renderPassDesc.nextInChain = nullptr;
		renderPassDesc.label = ToWGPUStringView("My render pass");
		renderPassDesc.colorAttachmentCount = 1;
		renderPassDesc.colorAttachments = &renderPassColorAttachment;
		renderPassDesc.depthStencilAttachment = nullptr;
		renderPassDesc.timestampWrites = nullptr;

		WGPURenderPassEncoder renderPass = wgpuCommandEncoderBeginRenderPass(encoder, &renderPassDesc);
		// Draw the triangle: 3 vertices, 1 instance, starting at vertex 0 and
		// instance 0. The vertex shader gets the index of each vertex.
		wgpuRenderPassEncoderSetPipeline(renderPass, m_Pipeline);
		wgpuRenderPassEncoderDraw(renderPass, 3, 1, 0, 0);
		wgpuRenderPassEncoderEnd(renderPass);
		wgpuRenderPassEncoderRelease(renderPass);

		// Finishing the encoder turns what it recorded into a command buffer.
		// The encoder cannot be used after this, so it is released right away.
		WGPUCommandBufferDescriptor commandBufferDesc = {};
		commandBufferDesc.nextInChain = nullptr;
		commandBufferDesc.label = ToWGPUStringView("Command buffer");
		WGPUCommandBuffer commandBuffer = wgpuCommandEncoderFinish(encoder, &commandBufferDesc);
		wgpuCommandEncoderRelease(encoder);

		// A command buffer can only be submitted once, so it is released after
		wgpuQueueSubmit(m_Queue, 1, &commandBuffer);
		wgpuCommandBufferRelease(commandBuffer);

		// At the end of the frame
		wgpuTextureViewRelease(targetView);
#ifndef __EMSCRIPTEN__
		wgpuSurfacePresent(m_Surface);
#endif
#ifdef WEBGPU_BACKEND_WGPU
		// With wgpu-native, the surface texture is released after presenting
		// instead of in GetNextSurfaceViewData()
		wgpuTextureRelease(surfaceTexture.texture);
#endif

		// The surface still works but no longer matches the window well, for
		// example after moving to a display with a different scale. It can only
		// be configured again once this frame's texture has been presented.
		if (surfaceTexture.status == WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal)
			ConfigureSurface();
	}

	// Check whether the user clicked on the close button (and any other
	// mouse/key event, which we don't use so far)
#ifdef __EMSCRIPTEN__
	// The browser calls this once per frame, so it must not block
	glfwPollEvents();
#else
	int width = 0;
	int height = 0;
	glfwGetFramebufferSize(m_Window, &width, &height);
	if (width > 0 && height > 0)
	{
		// A frame is drawn every iteration. With the Fifo present mode,
		// wgpuSurfacePresent waits for the display's refresh, which paces the
		// loop, so events are only polled here.
		glfwPollEvents();
	}
	else
	{
		// The window is minimized, so there is nothing to draw: sleep until an
		// event arrives (such as restoring the window) instead of spinning a
		// CPU core.
		glfwWaitEvents();
	}
#endif
}

bool CApp::IsRunning() const
{
	return m_Window && !glfwWindowShouldClose(m_Window);
}

WGPULimits CApp::GetRequiredLimits(WGPUAdapter adapter) const
{
	// Get adapter supported limits, in case we need them
	WGPULimits supportedLimits = WGPU_LIMITS_INIT;
	wgpuAdapterGetLimits(adapter, &supportedLimits);

	// WGPU_LIMITS_INIT leaves every limit undefined, which means "use the
	// default", so only the limits we rely on need setting.
	WGPULimits requiredLimits = WGPU_LIMITS_INIT;

	// We use at most 1 vertex attribute for now
	requiredLimits.maxVertexAttributes = 1;
	// We should also tell that we use 1 vertex buffers
	requiredLimits.maxVertexBuffers = 1;
	// Maximum size of a buffer is 6 vertices of 2 float each
	requiredLimits.maxBufferSize = 6 * 2 * sizeof(float);
	// Maximum stride between 2 consecutive vertices in the vertex buffer
	requiredLimits.maxVertexBufferArrayStride = 2 * sizeof(float);

	// These two limits are different because they are "minimum" limits,
	// they are the only ones we may forward from the adapter's supported
	// limits.
	requiredLimits.minUniformBufferOffsetAlignment = supportedLimits.minUniformBufferOffsetAlignment;
	requiredLimits.minStorageBufferOffsetAlignment = supportedLimits.minStorageBufferOffsetAlignment;

	return requiredLimits;
}

} // namespace HB
