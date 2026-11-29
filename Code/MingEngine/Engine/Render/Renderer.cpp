#include "MingEngine/Engine/Render/Renderer.hpp"

#include "MingEngine/Core/Clock.hpp"
#include "MingEngine/Core/Math/EulerAngles.hpp"
#include "MingEngine/Engine/Render/BuiltinShaders.hpp"
#include "MingEngine/Engine/Render/ConstantBuffer.hpp"
#include "MingEngine/Engine/Render/D3D11RenderBackend.hpp"
#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Engine/Render/PostProcessChain.hpp"
#include "MingEngine/Engine/Render/Projection.hpp"
#include "MingEngine/Engine/Render/RenderContext.hpp"
#include "MingEngine/Engine/Render/VertexBuffer.hpp"

#include <algorithm>
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"

namespace
{

// clang-format off
const uint8_t kDefaultWhiteTexture[16] =
{
	0xFF, 0xFF, 0xFF, 0xFF, // (0,0)
	0xFF, 0xFF, 0xFF, 0xFF, // (1,0)
	0xFF, 0xFF, 0xFF, 0xFF, // (0,1)
	0xFF, 0xFF, 0xFF, 0xFF  // (1,1)
};

const uint8_t kDefaultMagentaTexture[16] =
{
	0xFF, 0x00, 0xFF, 0xFF, // (0,0)
	0xFF, 0x00, 0xFF, 0xFF, // (1,0)
	0xFF, 0x00, 0xFF, 0xFF, // (0,1)
	0xFF, 0x00, 0xFF, 0xFF  // (1,1)
};

const uint8_t kDefaultNormalTexture[16] =
{
	0x80, 0x80, 0xFF, 0xFF, // (0,0)
	0x80, 0x80, 0xFF, 0xFF, // (1,0)
	0x80, 0x80, 0xFF, 0xFF, // (0,1)
	0x80, 0x80, 0xFF, 0xFF  // (1,1)
};

const uint8_t kDefaultSGETexture[16] =
{
	0x80, 0x80, 0x00, 0xFF, // (0,0)
	0x80, 0x80, 0x00, 0xFF, // (1,0)
	0x80, 0x80, 0x00, 0xFF, // (0,1)
	0x80, 0x80, 0x00, 0xFF  // (1,1)
};
// clang-format on

// The aspect ratio belongs to the Viewport, so the camera data never stores it.
// e.g. a 1920x1080 Viewport yields an aspect of 1.777
float GetViewportAspect(ViewportData const* viewport)
{
	if (viewport == nullptr || viewport->m_outputResolution.y <= 0)
	{
		return 1.f;
	}

	return (float)viewport->m_outputResolution.x / (float)viewport->m_outputResolution.y;
}

// Copy floating point RGB channels into the light constant buffers.
// e.g. Color::White becomes Vector3(1, 1, 1)
Vector3 GetColorAsRGB(Color const& color)
{
	return Vector3(color.r, color.g, color.b);
}

} // namespace

Renderer::Renderer(RendererServerConfig config) : m_config(config)
{
}

Renderer::~Renderer()
{
}

void Renderer::BindMethods()
{
}

void Renderer::Startup()
{
	if (m_renderBackend != nullptr)
	{
		return;
	}

	m_renderBackend = new D3D11RenderBackend(m_config);
	m_renderBackend->Startup();
	m_defaultWhiteTexture           = CreateGPUTexture("DefaultWhite", IntVec2(2, 2), 4, kDefaultWhiteTexture);
	m_defaultMagentaTexture         = CreateGPUTexture("DefaultMagenta", IntVec2(2, 2), 4, kDefaultMagentaTexture);
	m_defaultNormalTexture          = CreateGPUTexture("DefaultNormal", IntVec2(2, 2), 4, kDefaultNormalTexture);
	m_defaultSGETexture             = CreateGPUTexture("DefaultSGE", IntVec2(2, 2), 4, kDefaultSGETexture);
	m_postProcessCopyShader = GetBuiltinShaderResource("PostProcessCopy", BuiltinShaders::PostProcessCopy)->GetShaderRID();

	DebugRenderConfig debugConfig;
	debugConfig.m_renderer = this;
	DebugGizmos::Startup(debugConfig);
}

void Renderer::Shutdown()
{
	DebugGizmos::Shutdown();
	m_postProcessCopyShader = RID::Invalid;

	delete m_materialParameterBuffer;
	m_materialParameterBuffer         = nullptr;
	m_materialParameterBufferCapacity = 0;

	if (m_renderBackend != nullptr)
	{
		DestroyTexture(m_defaultWhiteTexture);
		DestroyTexture(m_defaultMagentaTexture);
		DestroyTexture(m_defaultNormalTexture);
		DestroyTexture(m_defaultSGETexture);
		m_defaultWhiteTexture   = RID::Invalid;
		m_defaultMagentaTexture = RID::Invalid;
		m_defaultNormalTexture  = RID::Invalid;
		m_defaultSGETexture     = RID::Invalid;

		m_renderBackend->Shutdown();
		delete m_renderBackend;
		m_renderBackend = nullptr;
	}
}

void Renderer::BeginFrame()
{
	DebugGizmos::BeginFrame();

	if (m_renderBackend != nullptr)
	{
		m_renderBackend->BeginFrame();
	}
}

void Renderer::EndFrame()
{
	if (m_renderBackend != nullptr)
	{
		m_renderBackend->EndFrame();
	}

	DebugGizmos::EndFrame();
}

void Renderer::CreateRenderingContext()
{
	m_renderBackend->CreateRenderingContext();
}

void Renderer::RenderViewport(ViewportData* viewport, CameraData* camera)
{
	if (viewport == nullptr)
	{
		return;
	}

	// 1) Ensure this Viewport owns correctly sized targets.
	// 2) Render world passes and post process into the output texture.
	// 3) Render UI on top without presenting to the back buffer here.
	if (!viewport->m_viewportOutputTexture.IsValid())
	{
		return;
	}

	if (camera == nullptr)
	{
		DebugGizmos::PrepareRenderRequests();
		RenderUI(viewport);
		return;
	}

	SetViewport(viewport->m_outputResolution, viewport->m_outputRect.m_mins);

	// The Renderer combines the camera with the Viewport aspect into one prepared result.
	Projection projection(*camera, GetViewportAspect(viewport));

	m_renderBackend->BindCamera(projection);
	PrepareConstants(viewport, projection);
	DebugGizmos::PrepareRenderRequests();

	auto sortPass = [](std::vector<RenderRequest>& requests)
	{
		std::stable_sort(
			requests.begin(),
			requests.end(),
			[](RenderRequest const& a, RenderRequest const& b)
			{
				return a.m_renderPriority < b.m_renderPriority;
			});
	};
	sortPass(viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::Skybox)]);
	sortPass(viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::Opaque)]);
	sortPass(viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::Transparent)]);
	sortPass(viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)]);
	sortPass(viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::EditorOverlay)]);

	RenderSkybox(viewport);
	RenderOpaque(viewport);
	RenderPostProcess(viewport, projection);
	m_renderBackend->BindRenderTarget(viewport->m_viewportOutputTexture);
	m_renderBackend->BindCamera(projection);
	for (RenderRequest const& request :
		 viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::EditorOverlay)])
	{
		ExecuteRenderRequest(request);
	}

	RenderUI(viewport);
}

void Renderer::ExecuteRenderRequest(RenderRequest const& request)
{
	MaterialData* prepared = g_engine->m_renderServer->GetMaterialData(request.m_material);
	if (prepared == nullptr)
	{
		return;
	}
	ShaderData* shader = ResolveShader(prepared->m_shader);
	if (shader == nullptr)
	{
		return;
	}
	auto const& material = *prepared;
	ModelConstants modelData;
	modelData.m_modelToWorld = request.m_modelToWorld;
	modelData.m_modelColor[0] = material.m_tint.r;
	modelData.m_modelColor[1] = material.m_tint.g;
	modelData.m_modelColor[2] = material.m_tint.b;
	modelData.m_modelColor[3] = material.m_tint.a;
	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Model, modelData);
	m_renderBackend->BindShader(shader);
	if (!material.m_parameterBytes.empty())
	{
		unsigned int size = static_cast<unsigned int>(material.m_parameterBytes.size());
		if (m_materialParameterBufferCapacity < size)
		{
			delete m_materialParameterBuffer;
			m_materialParameterBuffer = m_renderBackend->CreateConstantBuffer(size);
			m_materialParameterBufferCapacity = size;
		}
		m_renderBackend->CopyCPUToGPU(material.m_parameterBytes.data(), size, m_materialParameterBuffer);
		m_renderBackend->BindConstantBuffer(m_materialParameterBuffer, 6);
	}
	else
	{
		m_renderBackend->BindConstantBuffer(nullptr, 6);
	}

	// 1) Reset unused texture slots before applying this draw's bindings.
	m_renderBackend->UnbindAllShaderResourceViews();
	for (unsigned int slot = 0; slot < PostProcessTextureSlot::MaxSamplerSlots; ++slot)
	{
		m_renderBackend->BindSampler(SamplerMode::POINT_CLAMP, slot);
	}
	m_renderBackend->BindTexture(m_defaultWhiteTexture, SurfaceTextureSlot::Diffuse);
	m_renderBackend->BindTexture(m_defaultNormalTexture, SurfaceTextureSlot::Normal);
	m_renderBackend->BindTexture(m_defaultSGETexture, SurfaceTextureSlot::SGE);
	auto bind = [&](MaterialTextureBinding const& binding)
	{
		if (binding.m_slot >= PostProcessTextureSlot::MaxSamplerSlots)
		{
			return;
		}
		RID fallback = binding.m_slot == SurfaceTextureSlot::Normal ? m_defaultNormalTexture
			: binding.m_slot == SurfaceTextureSlot::SGE ? m_defaultSGETexture : m_defaultWhiteTexture;
		TextureData* texture = ResolveTexture(binding.m_texture);
		m_renderBackend->BindTexture(texture != nullptr ? texture : ResolveTexture(fallback), binding.m_slot);
		m_renderBackend->BindSampler(texture != nullptr ? binding.m_samplerMode : SamplerMode::POINT_CLAMP, binding.m_slot);
	};
	for (auto const& binding : material.m_textures)
	{
		bind(binding);
	}
	for (auto const& binding : request.m_textureOverrides)
	{
		bind(binding);
	}

	// 2) Restore fixed surface samplers after per-texture bindings.
	m_renderBackend->BindSampler(SamplerMode::POINT_CLAMP, SurfaceSamplerSlot::PointClamp);
	m_renderBackend->BindSampler(SamplerMode::BILINEAR_CLAMP, SurfaceSamplerSlot::BilinearClamp);
	m_renderBackend->BindSampler(SamplerMode::POINT_WRAP, SurfaceSamplerSlot::PointWrap);
	m_renderBackend->BindSampler(SamplerMode::BILINEAR_WRAP, SurfaceSamplerSlot::BilinearWrap);

	if (request.m_indexBuffer != nullptr)
	{
		m_renderBackend->DrawIndexedVertexBuffer(request.m_vertexBuffer, request.m_indexBuffer);
	}
	else if (request.m_vertexBuffer != nullptr)
	{
		m_renderBackend->DrawVertexBuffer(request.m_vertexBuffer);
	}
}

void Renderer::ResizeViewport(ViewportData* viewport, IntVec2 dimensions)
{
	if (viewport == nullptr)
	{
		return;
	}

	if (dimensions.x <= 0 || dimensions.y <= 0)
	{
		return;
	}

	viewport->m_outputResolution = dimensions;
	viewport->m_outputRect = AABB2(Vector2::Zero, (Vector2)dimensions);
	auto refresh = [&](RID& target, char const* name, bool depth = false)
	{
		RID replacement = depth ? CreateDepthStencilTexture(name, dimensions) : CreateRenderTargetTexture(name, dimensions);
		if (!replacement.IsValid())
		{
			return;
		}
		auto* old = ResolveTexture(target);
		if (old != nullptr)
		{
			old->Swap(*ResolveTexture(replacement));
			DestroyTexture(replacement);
		}
		else
		{
			target = replacement;
		}
	};
	refresh(viewport->m_viewportOutputTexture, "ViewportOutput");
	refresh(viewport->m_sceneColorTexture, "SceneColor");
	refresh(viewport->m_sceneDepthTexture, "SceneDepth", true);
	refresh(viewport->m_sceneNormalTexture, "SceneNormal");
	refresh(viewport->m_pingTexture, "Ping");
	refresh(viewport->m_pongTexture, "Pong");

	m_renderBackend->ClearRenderTarget(viewport->m_sceneNormalTexture, Color(128.f / 255.f, 128.f / 255.f, 128.f / 255.f, 1.f));
	m_renderBackend->ClearDepthStencil(viewport->m_sceneDepthTexture);
}

void Renderer::DestroyViewportResources(ViewportData* viewport)
{
	if (viewport == nullptr)
	{
		return;
	}

	// Keep destruction centralized so every raw pointer is cleared immediately.
	RID* textures[] = {
		&viewport->m_viewportOutputTexture, &viewport->m_sceneColorTexture, &viewport->m_sceneDepthTexture,
		&viewport->m_sceneNormalTexture,    &viewport->m_pingTexture,       &viewport->m_pongTexture,
	};

	for (RID* texture : textures)
	{
		if (texture->IsValid())
		{
			DestroyTexture(*texture);
			*texture = RID::Invalid;
		}
	}
}

void Renderer::SetViewport(IntVec2 dimensions, IntVec2 topLeft)
{
	m_renderBackend->SetViewport(dimensions, topLeft);
}

void Renderer::ClearSceneTargets(ViewportData* viewport)
{
	if (viewport == nullptr)
	{
		return;
	}

	m_renderBackend->ClearRenderTarget(viewport->m_viewportOutputTexture, viewport->m_clearColor);
	m_renderBackend->ClearRenderTarget(viewport->m_sceneColorTexture, viewport->m_clearColor);
	m_renderBackend->ClearRenderTarget(viewport->m_sceneNormalTexture, Color(128.f / 255.f, 128.f / 255.f, 128.f / 255.f, 1.f));
	m_renderBackend->ClearDepthStencil(viewport->m_sceneDepthTexture);
}

void Renderer::CopyTextureToBackBuffer(RID colorTexture)
{
	if (!colorTexture.IsValid())
	{
		return;
	}
	m_renderBackend->BindBackBuffer();
	m_renderBackend->BindPostProcessInputs(colorTexture, m_defaultWhiteTexture, m_defaultNormalTexture);
	RID copyShader = m_postProcessCopyShader;
	m_renderBackend->DrawFullscreenTriangle(copyShader, L"FinalCopyToBackBuffer");
	m_renderBackend->UnbindAllShaderResourceViews();
}

void Renderer::PrepareConstants(ViewportData const* viewport, Projection const& projection)
{
	// 1) The shaders read their lights from one constant buffer, so the collected lights are copied in here.
	// 2) Positional lights land in the omni or the spot array depending on their LightData::m_type.
	LightConstants lightConstants = {};

	ViewportData::LightInstance const& directionalLight = viewport->m_directionalLight;
	if (directionalLight.m_instance != nullptr)
	{
		GPUDirectionalLight& gpuLight = lightConstants.m_directionalLight;

		gpuLight.m_direction = directionalLight.m_instance->m_transform.GetIBasis3D().GetNormalized();
		gpuLight.m_intensity = directionalLight.m_lightData->m_intensity;
		gpuLight.m_color     = GetColorAsRGB(directionalLight.m_lightData->m_color);
	}

	for (ViewportData::LightInstance const& lightInstance : viewport->m_pointLights)
	{
		LightData const& lightData = *lightInstance.m_lightData;
		Matrix4x4 const& transform = lightInstance.m_instance->m_transform;

		// Lights beyond the shader arrays are dropped, because the counts would otherwise overrun them.
		if (lightData.m_type == LightType::Spot)
		{
			if (lightConstants.m_spotLightCount >= kMaxSpotLights)
			{
				continue;
			}

			GPUSpotLight& gpuLight = lightConstants.m_spotLights[lightConstants.m_spotLightCount++];

			gpuLight.m_position        = transform.GetTranslation3D();
			gpuLight.m_range           = lightData.m_range;
			gpuLight.m_direction       = transform.GetIBasis3D().GetNormalized();
			gpuLight.m_intensity       = lightData.m_intensity;
			gpuLight.m_color           = GetColorAsRGB(lightData.m_color);
			gpuLight.m_attenuation     = lightData.m_attenuation;
			gpuLight.m_spotAngle       = lightData.m_spotAngle;
			gpuLight.m_spotAttenuation = lightData.m_spotAttenuation;
			continue;
		}

		if (lightConstants.m_pointLightCount >= kMaxPointLights)
		{
			continue;
		}

		GPUOmniLight& gpuLight = lightConstants.m_pointLights[lightConstants.m_pointLightCount++];

		gpuLight.m_position    = transform.GetTranslation3D();
		gpuLight.m_range       = lightData.m_range;
		gpuLight.m_color       = GetColorAsRGB(lightData.m_color);
		gpuLight.m_intensity   = lightData.m_intensity;
		gpuLight.m_attenuation = lightData.m_attenuation;
	}

	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Light, lightConstants);

	// Prepare post-process constants
	PostProcessConstants postProcessConstants;
	postProcessConstants.m_screenDimensions = (Vector2)viewport->m_outputResolution;
	postProcessConstants.m_cameraNear       = projection.GetNearZ();
	postProcessConstants.m_cameraFar        = projection.GetFarZ();
	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::PostProcess, postProcessConstants);

	// Prepare frame constants
	// TODO: Actually the renderer should not be responsible for tracking time
	// this should be passed in from the game or engine layer
	FrameConstants frameConstants;
	Clock&         systemClock    = Clock::GetSystemClock();
	frameConstants.m_time         = (float)systemClock.GetTotalSeconds();
	frameConstants.m_deltaSeconds = (float)systemClock.GetDeltaSeconds();
	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Frame, frameConstants);
}

void Renderer::RenderOpaque(ViewportData* viewport)
{
	m_renderBackend->BindRenderTargets(
		viewport->m_sceneColorTexture,
		viewport->m_sceneDepthTexture,
		viewport->m_sceneNormalTexture);

	// 1) Scene opaque objects write depth first
	for (RenderRequest const& request : viewport->m_renderRequests[(int)RenderRequestPass::Opaque])
	{
		ExecuteRenderRequest(request);
	}

	// 2) Gizmos world objects
	//    X-Ray objects use DepthMode::DISABLED / future GREATER to draw behind geometry.
	//    Normal objects use DepthMode::READ_WRITE_LESS_EQUAL to draw in front.
	for (RenderRequest const& request : DebugGizmos::GetRenderRequests(RenderRequestPass::Opaque))
	{
		ExecuteRenderRequest(request);
	}
}

void Renderer::RenderSkybox(ViewportData const* viewport)
{
	m_renderBackend->BindRenderTargets(viewport->m_sceneColorTexture, viewport->m_sceneDepthTexture, RID::Invalid);

	for (RenderRequest const& request : viewport->m_renderRequests[(int)RenderRequestPass::Skybox])
	{
		ExecuteRenderRequest(request);
	}
}

void Renderer::RenderPostProcess(ViewportData* viewport, Projection const& projection)
{
	PostProcessContext context;
	context.m_camera           = &projection;
	context.m_sceneColor       = viewport->m_sceneColorTexture;
	context.m_sceneDepth       = viewport->m_sceneDepthTexture;
	context.m_sceneNormal      = viewport->m_sceneNormalTexture;
	context.m_ping             = viewport->m_pingTexture;
	context.m_pong             = viewport->m_pongTexture;
	context.m_outputResolution = viewport->m_outputResolution;

	RID finalColor = viewport->m_postProcessChain.Render(*m_renderBackend, context);

	m_renderBackend->BindRenderTarget(viewport->m_viewportOutputTexture);
	m_renderBackend->BindPostProcessInputs(finalColor, viewport->m_sceneDepthTexture, viewport->m_sceneNormalTexture);
	RID copyShader = m_postProcessCopyShader;
	m_renderBackend->DrawFullscreenTriangle(copyShader, L"CopyPostProcessToOutput");
	m_renderBackend->UnbindAllShaderResourceViews();
}

void Renderer::RenderUI(ViewportData const* viewport)
{
	SetViewport(viewport->m_outputResolution, viewport->m_outputRect.m_mins);

	// UI uses a top-left origin with Y down, and one unit is one output pixel.
	// e.g. (0,0) is the top-left and (1920,1080) is the bottom-right
	CameraData uiCameraData;
	uiCameraData.m_mode  = CameraMode::Orthographic;
	uiCameraData.m_size  = (float)viewport->m_outputResolution.y;
	uiCameraData.m_nearZ = 0.f;
	uiCameraData.m_farZ  = 1.f;

	Projection uiProjection(uiCameraData, GetViewportAspect(viewport), true);
	m_renderBackend->BindCamera(uiProjection);

	m_renderBackend->BindRenderTarget(viewport->m_viewportOutputTexture);

	// 3) Gizmos screen text / messages
	if (viewport->m_presentToScreen || viewport->m_camera.IsValid())
	{
		for (RenderRequest const& request : DebugGizmos::GetRenderRequests(RenderRequestPass::UI))
		{
			ExecuteRenderRequest(request);
		}
	}

	std::vector<RenderRequest> const& uiRequests = viewport->m_renderRequests[(int)RenderRequestPass::UI];
	for (size_t requestIndex = 0; requestIndex < uiRequests.size(); ++requestIndex)
	{
		ExecuteRenderRequest(uiRequests[requestIndex]);
	}
}

ShaderData* Renderer::CreateShader(
	std::string const& shaderName, std::string const& shaderSource, std::string const& shaderSourcePath)
{
	return m_renderBackend->CreateShader(shaderName, shaderSource, shaderSourcePath);
}

Ref<ShaderResource> Renderer::GetBuiltinShaderResource(std::string const& name, std::string_view source, ShaderConfig config)
{
	return g_engine->m_renderServer->GetBuiltinShaderResource(name, source, config);
}

RID Renderer::CreateGPUTexture(
	char const* name, IntVec2 dimensions, int bytesPerTexel, uint8_t const* texelData)
{
	return g_engine->m_renderServer->TextureRegister(m_renderBackend->CreateGPUTexture(name, dimensions, bytesPerTexel, texelData));
}

RID Renderer::CreateRenderTargetTexture(char const* name, IntVec2 dimensions)
{
	return g_engine->m_renderServer->TextureRegister(m_renderBackend->CreateRenderTargetTexture(name, dimensions));
}

RID Renderer::CreateDepthStencilTexture(char const* name, IntVec2 dimensions)
{
	return g_engine->m_renderServer->TextureRegister(m_renderBackend->CreateDepthStencilTexture(name, dimensions));
}

void Renderer::DestroyTexture(RID texture)
{
	if (m_renderBackend != nullptr)
	{
		g_engine->m_renderServer->TextureFree(texture);
	}
}

VertexBuffer* Renderer::CreateVertexBuffer(const unsigned int size, unsigned int stride)
{
	return m_renderBackend->CreateVertexBuffer(size, stride);
}

VertexBuffer* Renderer::CreateVertexBuffer(void const* data, const unsigned int byteSize, unsigned int stride)
{
	return m_renderBackend->CreateVertexBuffer(data, byteSize, stride);
}

ConstantBuffer* Renderer::CreateConstantBuffer(const unsigned int size)
{
	return m_renderBackend->CreateConstantBuffer(size);
}

IndexBuffer* Renderer::CreateIndexBuffer(const unsigned int size)
{
	return m_renderBackend->CreateIndexBuffer(size);
}

IndexBuffer* Renderer::CreateIndexBuffer(void const* data, const unsigned int byteSize, const unsigned int stride)
{
	return m_renderBackend->CreateIndexBuffer(data, byteSize, stride);
}

void Renderer::UpdateVertexBuffer(VertexBuffer* vertexBuffer, void const* data, unsigned int byteSize)
{
	if (vertexBuffer == nullptr)
	{
		return;
	}

	vertexBuffer->Resize(byteSize);
	CopyCPUToGPU(data, byteSize, vertexBuffer);
}

void Renderer::CopyCPUToGPU(const void* data, unsigned int size, VertexBuffer* vertexBuffer)
{
	m_renderBackend->CopyCPUToGPU(data, size, vertexBuffer);
}

void Renderer::CopyCPUToGPU(const void* data, unsigned int size, ConstantBuffer* constantBuffer)
{
	m_renderBackend->CopyCPUToGPU(data, size, constantBuffer);
}

void Renderer::CopyCPUToGPU(const void* data, unsigned int size, IndexBuffer* indexBuffer)
{
	m_renderBackend->CopyCPUToGPU(data, size, indexBuffer);
}

void Renderer::BindConstantBuffer(ConstantBuffer* constantBuffer, int slot)
{
	m_renderBackend->BindConstantBuffer(constantBuffer, slot);
}

void Renderer::BindBackBuffer()
{
	m_renderBackend->BindBackBuffer();
}

void Renderer::ResizeBackBuffer(IntVec2 newDimensions)
{
	m_renderBackend->ResizeBackBuffer(newDimensions);
}
