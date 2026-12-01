#include "MingEngine/Engine/Render/RenderServer.hpp"
#include <functional>
#include "MingEngine/Scene/Resource/StandardMaterial2D.hpp"
#include "MingEngine/Scene/Resource/StandardMaterial3D.hpp"

#include "MingEngine/Core/Math/Rect2.hpp"
#include "MingEngine/Core/Memory.hpp"
#include "MingEngine/Core/Object/Callable.hpp"
#include "MingEngine/Core/Object/ClassDatabase.hpp"
#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/BuiltinShaders.hpp"
#include "MingEngine/Engine/Render/IndexBuffer.hpp"
#include "MingEngine/Core/Clock.hpp"
#include "MingEngine/Engine/Render/ConstantBuffer.hpp"
#include "MingEngine/Engine/Render/D3D11RenderBackend.hpp"
#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Engine/Render/Render2D/Render2D.hpp"
#include "MingEngine/Engine/Render/Render3D/Render3D.hpp"
#include "MingEngine/Engine/Render/VertexBuffer.hpp"
#include "MingEngine/Engine/Window/WindowSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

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

Vertex InterpolateCanvasVertex(Vertex const& a, Vertex const& b, float t)
{
	auto channel = [t](float x, float y)
	{
		return x + (y - x) * t;
	};
	return Vertex(
		a.m_position + (b.m_position - a.m_position) * t,
		Color(
			channel(a.m_color.r, b.m_color.r),
			channel(a.m_color.g, b.m_color.g),
			channel(a.m_color.b, b.m_color.b),
			channel(a.m_color.a, b.m_color.a)),
		a.m_uv + (b.m_uv - a.m_uv) * t);
}

std::vector<Vertex> PrepareCanvasTriangles(
	std::vector<Vertex> const& source, Vector2 const& position, AABB2 const* clip)
{
	std::vector<Vertex> result;
	result.reserve(source.size());
	if (clip == nullptr)
	{
		result = source;
		for (Vertex& vertex : result)
		{
			vertex.m_position.x += position.x;
			vertex.m_position.y += position.y;
		}
		return result;
	}

	for (size_t triangle = 0; triangle + 2 < source.size(); triangle += 3)
	{
		std::array<Vertex, 8> polygon;
		size_t                polygonSize = 3;
		for (size_t i = 0; i < polygonSize; ++i)
		{
			polygon[i] = source[triangle + i];
			polygon[i].m_position.x += position.x;
			polygon[i].m_position.y += position.y;
		}

		if (clip != nullptr)
		{
			for (int side = 0; side < 4 && polygonSize > 0; ++side)
			{
				bool const  horizontal = side % 2 == 0;
				float const bound      = side == 0   ? clip->m_mins.x
										 : side == 1 ? clip->m_mins.y
										 : side == 2 ? clip->m_maxs.x
													 : clip->m_maxs.y;
				auto        distance   = [=](Vertex const& vertex)
				{
					float const coordinate = horizontal ? vertex.m_position.x : vertex.m_position.y;
					return side < 2 ? coordinate - bound : bound - coordinate;
				};
				std::array<Vertex, 8> output;
				size_t                outputSize       = 0;
				Vertex                previous         = polygon[polygonSize - 1];
				float                 previousDistance = distance(previous);
				for (size_t i = 0; i < polygonSize; ++i)
				{
					Vertex const& current         = polygon[i];
					float const   currentDistance = distance(current);
					if ((previousDistance < 0.f && currentDistance > 0.f)
						|| (previousDistance > 0.f && currentDistance < 0.f))
					{
						output[outputSize++] = InterpolateCanvasVertex(
							previous,
							current,
							previousDistance / (previousDistance - currentDistance));
					}

					if (currentDistance >= 0.f)
					{
						output[outputSize++] = current;
					}

					previous         = current;
					previousDistance = currentDistance;
				}
				polygon     = output;
				polygonSize = outputSize;
			}
		}

		for (size_t i = 1; i + 1 < polygonSize; ++i)
		{
			result.insert(result.end(), { polygon[0], polygon[i], polygon[i + 1] });
		}
	}
	return result;
}
}

RenderServer::RenderServer(RendererServerConfig config)
{
	m_renderBackend = MemNew<D3D11RenderBackend>(config);
	m_render2D = MemNew<Render2D>(*this, *m_renderBackend);
	m_render3D = MemNew<Render3D>(*this, *m_renderBackend);
}

RenderServer::~RenderServer()
{
	Shutdown();
	MemDelete(m_render2D);
	MemDelete(m_render3D);
	MemDelete(m_renderBackend);
}

void RenderServer::BindMethods()
{
	ClassDatabase::BindMethod("OnWindowResized", &RenderServer::OnWindowResized, { "width", "height" });
}

void RenderServer::Startup()
{
	if (m_started)
	{
		return;
	}

	m_renderBackend->Startup();
	m_defaultWhiteTexture = CreateGPUTexture("DefaultWhite", IntVec2(2, 2), 4, kDefaultWhiteTexture);
	m_defaultMagentaTexture = CreateGPUTexture("DefaultMagenta", IntVec2(2, 2), 4, kDefaultMagentaTexture);
	m_defaultNormalTexture = CreateGPUTexture("DefaultNormal", IntVec2(2, 2), 4, kDefaultNormalTexture);
	m_defaultSGETexture = CreateGPUTexture("DefaultSGE", IntVec2(2, 2), 4, kDefaultSGETexture);
	m_copyShader = GetBuiltinShaderResource("PostProcessCopy", BuiltinShaders::PostProcessCopy)->GetShaderRID();

	DebugRenderConfig debugConfig;
	debugConfig.m_renderServer = this;
	DebugGizmos::Startup(debugConfig);

	// Engine-facing default resources live here, so other systems never reach into the Backend.
	// e.g. a mesh without a material, or a request without a shader, falls back to one of these
	m_defaultUnlit      = GetBuiltinShaderResource("DefaultUnlit", BuiltinShaders::DefaultUnlit);
	m_defaultUI         = GetBuiltinShaderResource("DefaultUI", BuiltinShaders::DefaultUI);
	m_defaultLit        = GetBuiltinShaderResource("DefaultLit", BuiltinShaders::DefaultLit);
	m_defaultMaterial   = CreateRef<StandardMaterial3D>();
	m_defaultMaterial2D = CreateRef<StandardMaterial2D>();

	// Empty texture slots keep the shared default textures bound, so a plain mesh renders white.
	// e.g. the default material only carries the lit shader and leaves every texture slot empty
	m_defaultMaterial->PrepareShader();
	m_defaultMaterial2D->PrepareShader();

	if (WindowSystem* windowSystem = g_engine->m_windowSystem)
	{
		windowSystem->Connect("framebuffer_resized", Callable(this, "OnWindowResized"));
	}

	m_started = true;
}

void RenderServer::Shutdown()
{
	if (!m_started)
	{
		return;
	}

	if (WindowSystem* windowSystem = g_engine->m_windowSystem)
	{
		windowSystem->Disconnect("framebuffer_resized", Callable(this, "OnWindowResized"));
	}

	DebugGizmos::Shutdown();

	for (RID viewport : m_viewportOwner.GetRIDList())
	{
		DestroyViewportResources(m_viewportOwner.GetOrNull(viewport));
		for (auto& requests : m_viewportOwner.GetOrNull(viewport)->m_renderRequests)
		{
			requests.clear();
		}
	}
	for (RID material : m_materialOwner.GetRIDList())
	{
		MaterialFree(material);
	}

	// 1) Detach light bases before releasing registered lights.
	for (RID lightRID : m_lightOwner.GetRIDList())
	{
		LightFree(lightRID);
	}

	// 2) Release every registered GPU resource while the Backend is still alive.
	//    Releasing them later would be reported as a live D3D object leak.
	for (RID meshRID : m_meshOwner.GetRIDList())
	{
		MeshFree(meshRID);
	}

	for (RID textureRID : m_textureOwner.GetRIDList())
	{
		TextureFree(textureRID);
	}

	for (RID vertexBufferRID : m_vertexBufferOwner.GetRIDList())
	{
		FreeVertexBuffer(vertexBufferRID);
	}

	for (RID indexBufferRID : m_indexBufferOwner.GetRIDList())
	{
		FreeIndexBuffer(indexBufferRID);
	}

	for (RID canvasItemRID : m_canvasItemOwner.GetRIDList())
	{
		CanvasItemFree(canvasItemRID);
	}

	// 3) The defaults own builtin shader resources, so they are released before the Backend shuts down.
	m_defaultMaterial   = nullptr;
	m_defaultMaterial2D = nullptr;
	m_defaultLit        = nullptr;
	m_defaultUnlit      = nullptr;
	m_defaultUI         = nullptr;

	m_builtinShaderResources.clear();
	for (RID shader : m_shaderOwner.GetRIDList())
	{
		ShaderFree(shader);
	}
	m_materialSources.clear();
	m_transientMaterials.clear();
	m_copyShader = RID::Invalid;
	m_defaultWhiteTexture = RID::Invalid;
	m_defaultMagentaTexture = RID::Invalid;
	m_defaultNormalTexture = RID::Invalid;
	m_defaultSGETexture = RID::Invalid;
	m_renderBackend->Shutdown();
	m_started = false;
}

void RenderServer::BeginFrame()
{
	DebugGizmos::BeginFrame();
	m_renderBackend->BeginFrame();
	Clock& clock = Clock::GetSystemClock();
	FrameConstants frame = {};
	frame.m_time = (float)clock.GetTotalSeconds();
	frame.m_deltaSeconds = (float)clock.GetDeltaSeconds();
	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Frame, frame);
}

void RenderServer::EndFrame()
{
	m_renderBackend->EndFrame();
	DebugGizmos::EndFrame();
	for (RID material : m_transientMaterials)
	{
		MaterialFree(material);
	}
	m_transientMaterials.clear();
}

RID RenderServer::ViewportCreate()
{
	return m_viewportOwner.CreateRID();
}

void RenderServer::ViewportFree(RID viewport)
{
	ViewportData* viewportData = m_viewportOwner.GetOrNull(viewport);
	if (viewportData == nullptr)
	{
		return;
	}

	for (RID itemRID : m_canvasItemOwner.GetRIDList())
	{
		CanvasItemData* item = m_canvasItemOwner.GetOrNull(itemRID);
		if (item != nullptr && item->m_viewport == viewport)
		{
			CanvasItemSetViewport(itemRID, RID::Invalid);
		}
	}

	for (RID layerRID : viewportData->m_render2D.m_canvasLayers)
	{
		CanvasLayerData* layer = m_canvasLayerOwner.GetOrNull(layerRID);
		if (layer != nullptr)
		{
			layer->m_viewport = RID::Invalid;
		}
	}

	// 1) GPU resources can only be released while the Backend is alive.
	// 2) Drop the RID from the owner before its storage is freed.
	if (m_started)
	{
		DestroyViewportResources(viewportData);
	}

	m_viewportOwner.Free(viewport);
}

void RenderServer::ViewportSetActive(RID viewport, bool active)
{
	ViewportData* viewportData = m_viewportOwner.GetOrNull(viewport);
	if (viewportData != nullptr)
	{
		viewportData->m_active = active;
	}
}

void RenderServer::ViewportSetClearColor(RID viewport, Color color)
{
	if (ViewportData* data = m_viewportOwner.GetOrNull(viewport))
	{
		data->m_clearColor = color;
	}
}

void RenderServer::ViewportSetResolution(RID viewport, IntVec2 size)
{
	ViewportData* viewportData = m_viewportOwner.GetOrNull(viewport);
	if (viewportData == nullptr || size.x <= 0 || size.y <= 0 || viewportData->m_outputResolution == size)
	{
		return;
	}

	// Resize rebuilds every render target owned by this Viewport.
	ResizeViewport(viewportData, size);
}

void RenderServer::ViewportBeginFrame(RID viewport)
{
	ViewportData* viewportData = m_viewportOwner.GetOrNull(viewport);
	if (viewportData == nullptr)
	{
		return;
	}

	// 1) Requests only describe the current frame.
	for (auto& requests : viewportData->m_renderRequests)
	{
		requests.clear();
	}

	// 2) Lights are collected again by PrepareViewportData(), so drop the previous frame.
	viewportData->m_render3D.m_directionalLight = {};
	viewportData->m_render3D.m_pointLights.clear();
}

void RenderServer::ViewportSetPostProcessChain(RID viewport, PostProcessChain const& chain)
{
	if (ViewportData* data = m_viewportOwner.GetOrNull(viewport))
	{
		data->m_render3D.m_postProcessChain = chain;
	}
}

void RenderServer::ViewportSetCamera(RID viewport, RID camera)
{
	ViewportData* viewportData = m_viewportOwner.GetOrNull(viewport);
	if (viewportData != nullptr)
	{
		viewportData->m_render3D.m_camera = camera;
	}
}

void RenderServer::ViewportFreeCamera(RID viewport, RID camera)
{
	ViewportData* viewportData = m_viewportOwner.GetOrNull(viewport);

	// Only the camera that is currently bound clears itself, so another camera's
	// binding survives when a different camera leaves the tree.
	if (viewportData != nullptr && viewportData->m_render3D.m_camera == camera)
	{
		viewportData->m_render3D.m_camera = RID::Invalid;
	}
}

void RenderServer::ViewportSubmitRenderRequest(RID viewport, RenderRequest const& request)
{
	ViewportData* viewportData = m_viewportOwner.GetOrNull(viewport);
	if (viewportData == nullptr)
	{
		return;
	}

	RenderRequest preparedRequest = request;
	if (!preparedRequest.m_material.IsValid())
	{
		preparedRequest.m_material = PrepareMaterial(*m_defaultMaterial);
	}

	viewportData->m_renderRequests[static_cast<size_t>(preparedRequest.m_pass)].push_back(preparedRequest);
}

RID RenderServer::ViewportGetTexture(RID viewport) const
{
	ViewportData const* viewportData = m_viewportOwner.GetOrNull(viewport);
	return viewportData != nullptr ? viewportData->m_viewportOutputTexture : RID::Invalid;
}

RID RenderServer::LightCreate(LightType type)
{
	LightData light;
	light.m_type = type;
	return m_lightOwner.CreateRID(light);
}

void RenderServer::LightFree(RID rid)
{
	if (m_lightOwner.GetOrNull(rid) == nullptr)
	{
		return;
	}

	// 1) Detach every instance before releasing its light data.
	for (RID instanceRID : m_instanceOwner.GetRIDList())
	{
		Instance3D* instance = m_instanceOwner.GetOrNull(instanceRID);
		if (instance->m_baseType == Instance3DBaseType::Light && instance->m_base == rid)
		{
			Instance3DSetBase(instanceRID, RID::Invalid);
		}
	}

	// 2) Release the light independently of its instances.
	m_lightOwner.Free(rid);
}

void RenderServer::LightSetColor(RID rid, Color const& color)
{
	LightData* light = m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_color = color;
	}
}

void RenderServer::LightSetIntensity(RID rid, float intensity)
{
	LightData* light = m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_intensity = intensity;
	}
}

void RenderServer::LightSetRange(RID rid, float range)
{
	LightData* light = m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_range = range;
	}
}

void RenderServer::LightSetAttenuation(RID rid, float attenuation)
{
	LightData* light = m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_attenuation = attenuation;
	}
}

void RenderServer::LightSetSpotAngle(RID rid, float angle)
{
	LightData* light = m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_spotAngle = angle;
	}
}

void RenderServer::LightSetSpotAttenuation(RID rid, float attenuation)
{
	LightData* light = m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_spotAttenuation = attenuation;
	}
}

RID RenderServer::CameraCreate()
{
	return m_cameraOwner.CreateRID();
}

void RenderServer::CameraFree(RID camera)
{
	if (m_cameraOwner.GetOrNull(camera) == nullptr)
	{
		return;
	}

	// 1) Detach every Viewport that still renders with this camera.
	for (RID viewportRID : m_viewportOwner.GetRIDList())
	{
		ViewportData* viewportData = m_viewportOwner.GetOrNull(viewportRID);
		if (viewportData != nullptr && viewportData->m_render3D.m_camera == camera)
		{
			viewportData->m_render3D.m_camera = RID::Invalid;
		}
	}

	// 2) Release the camera independently of its viewports.
	m_cameraOwner.Free(camera);
}

void RenderServer::CameraSetTransform(RID camera, Matrix4x4 const& cameraToWorld)
{
	CameraData* cameraData = m_cameraOwner.GetOrNull(camera);
	if (cameraData != nullptr)
	{
		cameraData->m_cameraToWorld = cameraToWorld;
	}
}

void RenderServer::CameraSetPerspective(RID camera, float fovDegrees, float nearZ, float farZ)
{
	CameraData* cameraData = m_cameraOwner.GetOrNull(camera);
	if (cameraData != nullptr)
	{
		cameraData->m_mode       = CameraMode::Perspective;
		cameraData->m_fovDegrees = fovDegrees;
		cameraData->m_nearZ      = nearZ;
		cameraData->m_farZ       = farZ;
	}
}

void RenderServer::CameraSetOrthographic(RID camera, float size, float nearZ, float farZ)
{
	CameraData* cameraData = m_cameraOwner.GetOrNull(camera);
	if (cameraData != nullptr)
	{
		cameraData->m_mode  = CameraMode::Orthographic;
		cameraData->m_size  = size;
		cameraData->m_nearZ = nearZ;
		cameraData->m_farZ  = farZ;
	}
}

void RenderServer::Render()
{
	std::vector<RID> completed;
	std::vector<RID> visiting;

	// The reason why we do lamba is because we want something like dfs
	// If there is no sub viewport, things are easy, we just prepare the data and pass into renderer to render
	// If there is sub viewport, we need to prepare the sub viewport first(because it might be required by the parent viewport)
	// then render the parent viewport
	std::function<void(RID)> render = [&](RID viewportRID)
	{
		if (std::find(completed.begin(), completed.end(), viewportRID) != completed.end())
		{
			return;
		}

		ViewportData* data = m_viewportOwner.GetOrNull(viewportRID);
		if (data == nullptr || !data->m_active)
		{
			return;
		}

		if (std::find(visiting.begin(), visiting.end(), viewportRID) != visiting.end())
		{
			ERR_PRINT("Cyclic viewport texture dependency.\n");
			return;
		}

		visiting.push_back(viewportRID);
		for (RID itemRID : m_canvasItemOwner.GetRIDList())
		{
			CanvasItemData* item = m_canvasItemOwner.GetOrNull(itemRID);
			if (item == nullptr || item->m_viewport != viewportRID || !item->m_visible)
			{
				continue;
			}

			for (CanvasItemData::Command* command : item->m_commands)
			{
				if (command->type != CanvasItemData::Command::TYPE_RECT)
				{
					continue;
				}

				RID const source = static_cast<CanvasItemData::CommandRect*>(command)->viewportTexture;
				if (source.IsValid() && source != viewportRID)
				{
					render(source);
				}
			}
		}

		visiting.pop_back();
		PrepareViewportData(data);
		for (RID layer : data->m_render2D.m_canvasLayers)
		{
			PrepareCanvasLayerRequests(layer, viewportRID, data);
		}

		ClearSceneTargets(data);
		RenderViewport(data, m_cameraOwner.GetOrNull(data->m_render3D.m_camera));
		if (data->m_presentToScreen)
		{
			CopyTextureToBackBuffer(data->m_viewportOutputTexture);
		}

		completed.push_back(viewportRID);
	};

	for (RID viewport : m_viewportOwner.GetRIDList())
	{
		render(viewport);
	}
}

void RenderServer::PrepareCanvasLayerRequests(RID layer, RID viewport, ViewportData* viewportData)
{
	CanvasLayerData* layerData = m_canvasLayerOwner.GetOrNull(layer);
	if (layerData == nullptr || layerData->m_viewport != viewport)
	{
		return;
	}

	for (RID itemRID : layerData->m_children)
	{
		PrepareCanvasItemRequests(itemRID, viewport, viewportData, Vector2::Zero);
	}
}

void RenderServer::PrepareCanvasItemRequests(
	RID itemRID, RID viewport, ViewportData* viewportData, Vector2 const& parentPosition, AABB2 const* parentClip,
	TextureFilter parentFilter, TextureRepeat parentRepeat)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(itemRID);
	if (item == nullptr || item->m_viewport != viewport || !item->m_visible)
	{
		return;
	}

	Vector2 const     position = parentPosition + item->m_position;
	MaterialResource* material = item->m_material.IsValid() ? item->m_material.Get() : m_defaultMaterial2D.Get();
	TextureFilter filter = item->m_textureFilter != TextureFilter::Inherit ? item->m_textureFilter : parentFilter;
	TextureRepeat repeat = item->m_textureRepeat != TextureRepeat::Inherit ? item->m_textureRepeat : parentRepeat;
	auto baseMaterial = PrepareMaterial(*material);

	AABB2             clip;
	if (parentClip != nullptr)
	{
		clip = *parentClip;
	}

	if (item->m_clipContents)
	{
		AABB2 const ownClip(position, position + item->m_clipSize);
		clip       = parentClip == nullptr
						 ? ownClip
						 : AABB2(
							   Vector2(std::max(clip.m_mins.x, ownClip.m_mins.x), std::max(clip.m_mins.y, ownClip.m_mins.y)),
							   Vector2(std::min(clip.m_maxs.x, ownClip.m_maxs.x), std::min(clip.m_maxs.y, ownClip.m_maxs.y)));
		parentClip = &clip;
	}

	if (parentClip != nullptr && (clip.GetWidth() <= 0.f || clip.GetHeight() <= 0.f))
	{
		return;
	}

	if (!item->m_commands.empty())
	{
		for (CanvasItemData::Command* command : item->m_commands)
		{
			if (command->type == CanvasItemData::Command::TYPE_TRIANGLES)
			{
				auto const* triangles = static_cast<CanvasItemData::CommandTriangles const*>(command);
				auto        vertices  = PrepareCanvasTriangles(triangles->vertices, position, parentClip);
				if (vertices.empty())
				{
					continue;
				}

				unsigned int const byteSize = static_cast<unsigned int>(vertices.size() * sizeof(Vertex));
				if (command->vertexBuffer == nullptr)
				{
					command->vertexBuffer = m_renderBackend->CreateVertexBuffer(byteSize, sizeof(Vertex));
				}
				else if (command->vertexBuffer->GetSize() != byteSize)
				{
					command->vertexBuffer->Resize(byteSize);
				}

				m_renderBackend->CopyCPUToGPU(vertices.data(), byteSize, command->vertexBuffer);
				RenderRequest request;
				request.m_pass         = RenderRequestPass::UI;
				request.m_vertexBuffer = command->vertexBuffer;
				request.m_material = baseMaterial;
				viewportData->m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)].push_back(request);
				continue;
			}

			CanvasItemData::CommandRect const* rectCommand = static_cast<CanvasItemData::CommandRect const*>(command);

			Rect2 const& rect    = rectCommand->rect;
			Vector2      uvMin   = Vector2::Zero;
			Vector2      uvMax   = Vector2::One;
			RID texture = RID::Invalid;

			if (rectCommand->viewportTexture.IsValid())
			{
				if (rectCommand->viewportTexture == viewport)
				{
					continue;
				}

				texture = ViewportGetTexture(rectCommand->viewportTexture);
				if (!texture.IsValid())
				{
					continue;
				}
			}
			else if (rectCommand->texture.IsValid())
			{
				TextureData* textureData = m_textureOwner.GetOrNull(rectCommand->texture);
				if (textureData == nullptr || textureData->m_texture == nullptr)
				{
					continue;
				}

				texture = rectCommand->texture;

				if (rectCommand->hasRegion)
				{
					IntVec2 const dimensions = textureData->GetDimensions();
					if (dimensions.x <= 0 || dimensions.y <= 0)
					{
						continue;
					}

					Rect2 const& source = rectCommand->sourceRect;
					uvMin = Vector2(source.m_position.x / dimensions.x, source.m_position.y / dimensions.y);
					uvMax = Vector2(
						(source.m_position.x + source.m_size.x) / dimensions.x,
						(source.m_position.y + source.m_size.y) / dimensions.y);
				}

				if (rectCommand->isTiling)
				{
					IntVec2 const dimensions = textureData->GetDimensions();
					if (dimensions.x <= 0 || dimensions.y <= 0)
					{
						continue;
					}

					uvMax = Vector2(std::abs(rect.m_size.x) / dimensions.x, std::abs(rect.m_size.y) / dimensions.y);
				}
			}

			Vector2 minimum = position + rect.m_position;
			Vector2 maximum = minimum + rect.m_size;
			if (parentClip != nullptr)
			{
				if (minimum.x > maximum.x)
				{
					std::swap(minimum.x, maximum.x);
					std::swap(uvMin.x, uvMax.x);
				}

				if (minimum.y > maximum.y)
				{
					std::swap(minimum.y, maximum.y);
					std::swap(uvMin.y, uvMax.y);
				}

				Vector2 const clippedMin(std::max(minimum.x, clip.m_mins.x), std::max(minimum.y, clip.m_mins.y));
				Vector2 const clippedMax(std::min(maximum.x, clip.m_maxs.x), std::min(maximum.y, clip.m_maxs.y));
				if (clippedMax.x <= clippedMin.x || clippedMax.y <= clippedMin.y)
				{
					continue;
				}

				Vector2 const uvSize       = uvMax - uvMin;
				Vector2 const originalSize = maximum - minimum;
				uvMax                      = uvMin
											 + Vector2(
												 uvSize.x * (clippedMax.x - minimum.x) / originalSize.x,
												 uvSize.y * (clippedMax.y - minimum.y) / originalSize.y);
				uvMin += Vector2(
					uvSize.x * (clippedMin.x - minimum.x) / originalSize.x,
					uvSize.y * (clippedMin.y - minimum.y) / originalSize.y);
				minimum = clippedMin;
				maximum = clippedMax;
			}

			Vector3 const a(minimum.x, minimum.y, 0.f);
			Vector3 const b(maximum.x, minimum.y, 0.f);
			Vector3 const c(maximum.x, maximum.y, 0.f);
			Vector3 const d(minimum.x, maximum.y, 0.f);

			Vertex vertices[] = {
				Vertex(a, rectCommand->color, uvMin), Vertex(b, rectCommand->color, Vector2(uvMax.x, uvMin.y)),
				Vertex(c, rectCommand->color, uvMax), Vertex(a, rectCommand->color, uvMin),
				Vertex(c, rectCommand->color, uvMax), Vertex(d, rectCommand->color, Vector2(uvMin.x, uvMax.y)),
			};

			unsigned int const byteSize = sizeof(vertices);
			if (command->vertexBuffer == nullptr)
			{
				command->vertexBuffer = m_renderBackend->CreateVertexBuffer(byteSize, sizeof(Vertex));
			}

			m_renderBackend->CopyCPUToGPU(vertices, byteSize, command->vertexBuffer);

			RenderRequest request;
			request.m_pass         = RenderRequestPass::UI;
			request.m_vertexBuffer = command->vertexBuffer;
			request.m_material = baseMaterial;

			SamplerMode sampler = material->m_samplerMode;
			if (texture.IsValid())
			{
				bool nearest = filter == TextureFilter::Inherit
					? sampler == SamplerMode::POINT_CLAMP || sampler == SamplerMode::POINT_WRAP : filter == TextureFilter::Nearest;
				bool wrap = repeat == TextureRepeat::Inherit
					? sampler == SamplerMode::POINT_WRAP || sampler == SamplerMode::BILINEAR_WRAP : repeat == TextureRepeat::Enabled;
				sampler = nearest ? (wrap ? SamplerMode::POINT_WRAP : SamplerMode::POINT_CLAMP)
					: (wrap ? SamplerMode::BILINEAR_WRAP : SamplerMode::BILINEAR_CLAMP);
			}
			request.m_textureOverrides.push_back({SurfaceTextureSlot::Diffuse, texture, sampler});

			viewportData->m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)].push_back(request);
		}
	}

	AABB2 childrenClip;
	if (item->m_clipChildren)
	{
		AABB2 const ownClip(position, position + item->m_childrenClipSize);
		childrenClip = parentClip == nullptr ? ownClip
											 : AABB2(
												   Vector2(
													   std::max(parentClip->m_mins.x, ownClip.m_mins.x),
													   std::max(parentClip->m_mins.y, ownClip.m_mins.y)),
												   Vector2(
													   std::min(parentClip->m_maxs.x, ownClip.m_maxs.x),
													   std::min(parentClip->m_maxs.y, ownClip.m_maxs.y)));
		parentClip   = &childrenClip;
	}

	for (RID childRID : item->m_children)
	{
		PrepareCanvasItemRequests(childRID, viewport, viewportData, position, parentClip, filter, repeat);
	}
}

void RenderServer::OnWindowResized(int width, int height)
{
	m_renderBackend->ResizeBackBuffer(IntVec2(width, height));
}

RID RenderServer::CreateShader(std::string const& name, std::string const& source, std::string const& sourcePath, ShaderConfig config)
{
	ShaderData* shader = m_renderBackend->CreateShader(name, source, sourcePath);
	if (shader == nullptr)
	{
		return RID::Invalid;
	}
	config.m_name = name;
	shader->m_config = std::move(config);
	RID rid = m_shaderOwner.CreateRID();
	m_shaderOwner.GetOrNull(rid)->Swap(*shader);
	delete shader;
	return rid;
}

ShaderData* RenderServer::GetShaderData(RID shader)
{
	return m_shaderOwner.GetOrNull(shader);
}

TextureData* RenderServer::GetTextureData(RID texture)
{
	return m_textureOwner.GetOrNull(texture);
}

RID RenderServer::TextureRegister(TextureData* texture)
{
	if (texture == nullptr)
	{
		return RID::Invalid;
	}
	RID rid = m_textureOwner.CreateRID();
	m_textureOwner.GetOrNull(rid)->Swap(*texture);
	delete texture;
	return rid;
}

void RenderServer::ShaderFree(RID shader)
{
	m_shaderOwner.Free(shader);
}

void RenderServer::ShaderReplace(RID shader, RID replacement)
{
	ShaderData* target = m_shaderOwner.GetOrNull(shader);
	ShaderData* source = m_shaderOwner.GetOrNull(replacement);
	if (target != nullptr && source != nullptr && shader != replacement)
	{
		target->Swap(*source);
		ShaderFree(replacement);
	}
}

Ref<ShaderResource> RenderServer::GetBuiltinShaderResource(std::string const& name, std::string_view source, ShaderConfig config)
{
	if (name == "DefaultUI")
	{
		config.m_blendMode = BlendMode::ALPHA;
		config.m_depthMode = DepthMode::READ_ONLY_ALWAYS;
		config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
	}
	else if (name == "PostProcessCopy")
	{
		config.m_depthMode = DepthMode::DISABLED;
		config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
	}
	std::string key = name + ":" + std::to_string(static_cast<int>(config.m_blendMode)) + ":"
		+ std::to_string(static_cast<int>(config.m_depthMode)) + ":" + std::to_string(static_cast<int>(config.m_rasterizerMode));
	auto found = m_builtinShaderResources.find(key);
	if (found != m_builtinShaderResources.end())
	{
		return found->second;
	}
	RID shader = CreateShader(key, std::string(source), {}, config);
	if (!shader.IsValid())
	{
		return {};
	}
	auto resource = CreateRef<ShaderResource>();
	resource->SetName(name);
	resource->SetUniforms(BuiltinShaders::GetMaterialUniforms(name == "DefaultUI"));
	resource->SetShaderRID(shader);
	m_builtinShaderResources.emplace(key, resource);
	return resource;
}

RID RenderServer::CreateGPUTexture(char const* name, IntVec2 dimensions, int bytesPerTexel, uint8_t const* data)
{
	return TextureRegister(m_renderBackend->CreateGPUTexture(name, dimensions, bytesPerTexel, data));
}

void RenderServer::DestroyTexture(RID texture)
{
	TextureFree(texture);
}

VertexBuffer* RenderServer::CreateVertexBuffer(unsigned int size, unsigned int stride)
{
	return m_renderBackend->CreateVertexBuffer(size, stride);
}

VertexBuffer* RenderServer::CreateVertexBuffer(void const* data, unsigned int size, unsigned int stride)
{
	return m_renderBackend->CreateVertexBuffer(data, size, stride);
}

IndexBuffer* RenderServer::CreateIndexBuffer(unsigned int size)
{
	return m_renderBackend->CreateIndexBuffer(size);
}

IndexBuffer* RenderServer::CreateIndexBuffer(void const* data, unsigned int size, unsigned int stride)
{
	return m_renderBackend->CreateIndexBuffer(data, size, stride);
}

void RenderServer::UpdateVertexBuffer(VertexBuffer* buffer, void const* data, unsigned int size)
{
	if (buffer == nullptr)
	{
		return;
	}

	buffer->Resize(size);
	m_renderBackend->CopyCPUToGPU(data, size, buffer);
}

void RenderServer::CopyCPUToGPU(void const* data, unsigned int size, VertexBuffer* buffer)
{
	m_renderBackend->CopyCPUToGPU(data, size, buffer);
}

RID RenderServer::CanvasItemCreate()
{
	return m_canvasItemOwner.CreateRID();
}

void RenderServer::CanvasItemFree(RID rid)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr)
	{
		return;
	}

	CanvasItemSetParent(rid, RID::Invalid);
	for (RID childRID : item->m_children)
	{
		CanvasItemData* child = m_canvasItemOwner.GetOrNull(childRID);
		if (child != nullptr)
		{
			child->m_parent = RID::Invalid;
		}
	}

	m_canvasItemOwner.Free(rid);
}

void RenderServer::CanvasItemSetViewport(RID rid, RID viewport)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item != nullptr && (!viewport.IsValid() || m_viewportOwner.GetOrNull(viewport) != nullptr))
	{
		if (item->m_viewport != viewport)
		{
			CanvasItemSetParent(rid, RID::Invalid);
		}

		item->m_viewport = viewport;
	}
}

void RenderServer::CanvasItemSetParent(RID rid, RID parent)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr)
	{
		return;
	}

	CanvasItemData* parentItem = m_canvasItemOwner.GetOrNull(parent);
	if (parent.IsValid() && (parentItem == nullptr || parent == rid || parentItem->m_viewport != item->m_viewport))
	{
		return;
	}

	for (RID ancestor = parent; ancestor.IsValid();)
	{
		if (ancestor == rid)
		{
			return;
		}

		CanvasItemData* ancestorItem = m_canvasItemOwner.GetOrNull(ancestor);
		ancestor                     = ancestorItem != nullptr ? ancestorItem->m_parent : RID::Invalid;
	}

	if (CanvasItemData* oldParent = m_canvasItemOwner.GetOrNull(item->m_parent))
	{
		auto& children = oldParent->m_children;
		children.erase(std::remove(children.begin(), children.end(), rid), children.end());
	}

	if (CanvasLayerData* oldLayer = m_canvasLayerOwner.GetOrNull(item->m_layer))
	{
		auto& children = oldLayer->m_children;
		children.erase(std::remove(children.begin(), children.end(), rid), children.end());
	}

	item->m_parent = RID::Invalid;
	item->m_layer  = RID::Invalid;
	if (parentItem != nullptr)
	{
		item->m_parent = parent;
		parentItem->m_children.push_back(rid);
	}
}

void RenderServer::CanvasItemSetPosition(RID rid, Vector2 const& position)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item != nullptr)
	{
		item->m_position = position;
	}
}

void RenderServer::CanvasItemSetTextureFilter(RID item, TextureFilter filter)
{
	if (auto* data = m_canvasItemOwner.GetOrNull(item))
	{
		data->m_textureFilter = filter;
	}
}

void RenderServer::CanvasItemSetTextureRepeat(RID item, TextureRepeat repeat)
{
	if (auto* data = m_canvasItemOwner.GetOrNull(item))
	{
		data->m_textureRepeat = repeat;
	}
}

void RenderServer::CanvasItemSetMaterial(RID rid, Ref<MaterialResource> const& material)
{
	ERR_FAIL_COND_MSG(
		material.IsValid() && dynamic_cast<StandardMaterial2D*>(material.Get()) == nullptr,
		"CanvasItem requires a StandardMaterial2D.");
	if (CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid))
	{
		item->m_material = material;
	}
}

void RenderServer::CanvasItemSetClip(RID rid, bool enabled, Vector2 const& size)
{
	if (CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid))
	{
		item->m_clipContents = enabled;
		item->m_clipSize     = size;
	}
}

void RenderServer::CanvasItemSetVisible(RID rid, bool visible)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item != nullptr)
	{
		item->m_visible = visible;
	}
}

void RenderServer::CanvasItemClear(RID rid)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item != nullptr)
	{
		item->ClearCommands();
	}
}

void RenderServer::CanvasItemAddRect(RID rid, AABB2 const& rect, Color const& color)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr || rect.GetWidth() <= 0 || rect.GetHeight() <= 0)
	{
		return;
	}

	CanvasItemData::CommandRect* command = new CanvasItemData::CommandRect();
	command->rect.m_position             = rect.m_mins;
	command->rect.m_size                 = rect.m_maxs - rect.m_mins;
	command->color                       = color;
	item->m_commands.push_back(command);
}

void RenderServer::CanvasItemAddTriangles(RID rid, std::vector<Vertex> const& vertices)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr || vertices.empty() || vertices.size() % 3 != 0)
	{
		return;
	}

	for (Vertex const& vertex : vertices)
	{
		if (!std::isfinite(vertex.m_position.x) || !std::isfinite(vertex.m_position.y))
		{
			return;
		}
	}

	auto* command     = new CanvasItemData::CommandTriangles();
	command->vertices = vertices;
	item->m_commands.push_back(command);
}

void RenderServer::CanvasItemAddTextureRect(
	RID rid, RID texture, Rect2 const& rect, bool isTiling, Color const& color)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr || !texture.IsValid() || rect.GetSize().x == 0.0f || rect.GetSize().y == 0.0f)
	{
		return;
	}

	CanvasItemData::CommandRect* command = new CanvasItemData::CommandRect();
	command->texture                     = texture;
	command->rect                        = rect;
	command->isTiling                    = isTiling;
	command->color                       = color;
	item->m_commands.push_back(command);
}

void RenderServer::CanvasItemAddTextureRectRegion(
	RID rid, RID texture, Rect2 const& rect, Rect2 const& sourceRect, Color const& color)
{
	CanvasItemData* item = m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr || !texture.IsValid() || rect.m_size.x <= 0.0f || rect.m_size.y <= 0.0f
		|| sourceRect.m_size.x <= 0.0f || sourceRect.m_size.y <= 0.0f)
	{
		return;
	}

	auto* command       = new CanvasItemData::CommandRect();
	command->texture    = texture;
	command->rect       = rect;
	command->sourceRect = sourceRect;
	command->hasRegion  = true;
	command->color      = color;
	item->m_commands.push_back(command);
}

RID RenderServer::CanvasLayerCreate()
{
	return m_canvasLayerOwner.CreateRID();
}

void RenderServer::CanvasLayerFree(RID layer)
{
	CanvasLayerData* layerData = m_canvasLayerOwner.GetOrNull(layer);
	if (layerData == nullptr)
	{
		return;
	}

	CanvasLayerSetViewport(layer, RID::Invalid);
	for (RID childRID : layerData->m_children)
	{
		CanvasItemData* child = m_canvasItemOwner.GetOrNull(childRID);
		if (child != nullptr)
		{
			child->m_layer = RID::Invalid;
		}
	}

	m_canvasLayerOwner.Free(layer);
}

void RenderServer::CanvasLayerSetViewport(RID layer, RID viewport)
{
	CanvasLayerData* layerData = m_canvasLayerOwner.GetOrNull(layer);
	if (layerData == nullptr || (viewport.IsValid() && m_viewportOwner.GetOrNull(viewport) == nullptr))
	{
		return;
	}

	if (ViewportData* oldViewport = m_viewportOwner.GetOrNull(layerData->m_viewport))
	{
		auto& layers = oldViewport->m_render2D.m_canvasLayers;
		layers.erase(std::remove(layers.begin(), layers.end(), layer), layers.end());
	}

	layerData->m_viewport = viewport;
	if (ViewportData* newViewport = m_viewportOwner.GetOrNull(viewport))
	{
		newViewport->m_render2D.m_canvasLayers.push_back(layer);
	}
}

void RenderServer::CanvasLayerAddChild(RID layer, RID child)
{
	CanvasLayerData* layerData = m_canvasLayerOwner.GetOrNull(layer);
	CanvasItemData*  item      = m_canvasItemOwner.GetOrNull(child);
	if (layerData != nullptr && item != nullptr && layerData->m_viewport.IsValid()
		&& layerData->m_viewport == item->m_viewport)
	{
		CanvasItemSetParent(child, RID::Invalid);
		item->m_layer = layer;
		layerData->m_children.push_back(child);
	}
}

void RenderServer::CanvasLayerRemoveChild(RID layer, RID child)
{
	CanvasLayerData* layerData = m_canvasLayerOwner.GetOrNull(layer);
	CanvasItemData*  item      = m_canvasItemOwner.GetOrNull(child);
	if (layerData != nullptr && item != nullptr && item->m_layer == layer)
	{
		item->m_layer  = RID::Invalid;
		auto& children = layerData->m_children;

		// std::remove will move the matching child to the end of the vector and return an iterator to the new end.
		// Which basically means remove all the elements that equal to child
		children.erase(std::remove(children.begin(), children.end(), child), children.end());
	}
}

RID RenderServer::Instance3DCreate()
{
	return m_instanceOwner.CreateRID();
}

void RenderServer::Instance3DFree(RID instance)
{
	Instance3D const* data = m_instanceOwner.GetOrNull(instance);
	if (data == nullptr)
	{
		return;
	}

	// 1) Leave the Scenario list so Render() stops visiting this RID.
	// 2) Free the storage afterwards.
	ScenarioData* scenarioData = m_scenarioOwner.GetOrNull(data->m_scenario);
	if (scenarioData != nullptr)
	{
		auto const foundInstance =
			std::find(scenarioData->m_instances.begin(), scenarioData->m_instances.end(), instance);
		if (foundInstance != scenarioData->m_instances.end())
		{
			scenarioData->m_instances.erase(foundInstance);
		}
	}

	m_instanceOwner.Free(instance);
}

void RenderServer::Instance3DSetTransform(RID instance, Matrix4x4 const& transform)
{
	Instance3D* data = m_instanceOwner.GetOrNull(instance);
	if (data != nullptr)
	{
		data->m_transform = transform;
	}
}

void RenderServer::Instance3DSetVisible(RID instance, bool visible)
{
	Instance3D* data = m_instanceOwner.GetOrNull(instance);
	if (data != nullptr)
	{
		data->m_visible = visible;
	}
}

void RenderServer::Instance3DSetRenderPass(RID instance, RenderRequestPass pass)
{
	if (Instance3D* data = m_instanceOwner.GetOrNull(instance))
	{
		data->m_renderPass = pass;
	}
}

void RenderServer::Instance3DSetRenderPriority(RID instance, int priority)
{
	if (Instance3D* data = m_instanceOwner.GetOrNull(instance))
	{
		data->m_renderPriority = priority;
	}
}

void RenderServer::PrepareViewportData(ViewportData* viewportData)
{
	if (viewportData == nullptr)
	{
		return;
	}

	// 1) Requests and lights only describe the current frame.
	viewportData->m_render3D.m_directionalLight = {};
	viewportData->m_render3D.m_pointLights.clear();
	for (auto& requests : viewportData->m_renderRequests)
	{
		requests.clear();
	}

	RID           scenarioRID  = viewportData->m_render3D.m_scenario;
	ScenarioData* scenarioData = m_scenarioOwner.GetOrNull(scenarioRID);

	if (scenarioData == nullptr)
	{
		return;
	}

	// 2) Every instance of the Scenario contributes a request or a light.
	for (RID instanceRID : scenarioData->m_instances)
	{
		Instance3D* instance = m_instanceOwner.GetOrNull(instanceRID);
		if (instance == nullptr)
		{
			continue;
		}

		switch (instance->m_baseType)
		{
		case Instance3DBaseType::None:
			continue;
		case Instance3DBaseType::Mesh:
		{
			RenderRequest request = BuildInstance3DRenderRequest(instance);
			if (!request.IsValid())
			{
				continue;
			}

			viewportData->m_renderRequests[static_cast<size_t>(request.m_pass)].push_back(request);
			break;
		}

		case Instance3DBaseType::Light:
		{
			LightData* lightData = m_lightOwner.GetOrNull(instance->m_base);

			// Lights of invisible instances are dropped like their mesh counterparts.
			// e.g. SetVisible(false) on a Light3D removes its contribution for this frame
			if (lightData == nullptr || !instance->m_visible)
			{
				continue;
			}

			// Only the first directional light and kMaxPointLights positional lights reach the shader.
			// e.g. further lights of the Scene stay without a GPU counterpart this frame
			if (lightData->m_type == LightType::Directional)
			{
				if (viewportData->m_render3D.m_directionalLight.m_instance == nullptr)
				{
					viewportData->m_render3D.m_directionalLight = { instance, lightData };
				}

				break;
			}

			if (viewportData->m_render3D.m_pointLights.size() < static_cast<size_t>(kMaxPointLights))
			{
				viewportData->m_render3D.m_pointLights.push_back({ instance, lightData });
			}

			break;
		}
		}
	}
}

RenderRequest RenderServer::BuildInstance3DRenderRequest(Instance3D const* instance)
{
	RenderRequest request;

	// 1) Invisible instances never produce a request.
	// 2) The Base type decides how the instance is drawn.
	// 3) The mesh material fills shader, textures, tint and draw states.
	if (!instance->m_visible)
	{
		return request;
	}

	switch (instance->m_baseType)
	{
	case Instance3DBaseType::Mesh:
	{
		MeshData* meshData = m_meshOwner.GetOrNull(instance->m_base);
		if (meshData == nullptr)
		{
			return request;
		}

		VertexBufferData* vertexBufferData = m_vertexBufferOwner.GetOrNull(meshData->m_vertexBufferRID);
		if (vertexBufferData == nullptr)
		{
			return request;
		}

		request.m_vertexBuffer = vertexBufferData->m_vertexBuffer;

		if (meshData->m_indexBufferRID != RID::Invalid)
		{
			IndexBufferData* indexBufferData = m_indexBufferOwner.GetOrNull(meshData->m_indexBufferRID);
			if (indexBufferData == nullptr)
			{
				return request;
			}

			request.m_indexBuffer = indexBufferData->m_indexBuffer;
		}

		// Meshes without a material of their own fall back to the shared default material.
		MaterialResource* materialResource = meshData->m_materialResource.IsValid()
												 ? meshData->m_materialResource.Get()
												 : GetDefaultMaterialResource().Get();

		if (instance->m_materialOverride.IsValid())
		{
			materialResource = instance->m_materialOverride.Get();
		}

		if (materialResource != nullptr)
		{
			request.m_material = PrepareMaterial(*materialResource);
		}

		break;
	}

	case Instance3DBaseType::None:
		break;
	default:
		break;
	}

	request.m_modelToWorld   = instance->m_transform;
	request.m_pass           = instance->m_renderPass;
	request.m_renderPriority = instance->m_renderPriority;

	return request;
}

void RenderServer::MaterialFree(RID material)
{
	m_materialSources.erase(material);
	m_materialOwner.Free(material);
}

MaterialData* RenderServer::GetMaterialData(RID material)
{
	auto found = m_materialSources.find(material);
	if (found != m_materialSources.end())
	{
		auto* resource = ObjectDatabase::GetInstance<MaterialResource>(found->second);
		if (resource == nullptr)
		{
			return nullptr;
		}
		PrepareMaterial(*resource);
	}
	return m_materialOwner.GetOrNull(material);
}

RID RenderServer::MaterialCreateTransient(MaterialData const& data)
{
	RID rid = m_materialOwner.CreateRID(data);
	m_transientMaterials.push_back(rid);
	return rid;
}

RID RenderServer::PrepareMaterial(MaterialResource& resource)
{
	resource.PrepareShader();
	resource.UpdateShaderCache();
	if (!m_materialOwner.Exist(resource.m_materialRID))
	{
		resource.m_materialRID = m_materialOwner.CreateRID();
		resource.m_renderDirty = true;
		m_materialSources[resource.m_materialRID] = resource.GetObjectID();
	}
	auto& material = *m_materialOwner.GetOrNull(resource.m_materialRID);
	RID shader = resource.m_shaderResource.IsValid() && !resource.m_shaderResource->IsEmpty()
		? resource.m_shaderResource->GetShaderRID() : m_defaultUnlit->GetShaderRID();
	if (!resource.m_renderDirty && material.m_shader == shader)
	{
		return resource.m_materialRID;
	}
	material = {};
	material.m_shader = shader;
	resource.m_renderDirty = false;
	if (resource.m_shaderResource.IsValid())
	{
		for (auto const& uniform : resource.m_shaderResource->GetUniforms())
		{
			auto const& value = resource.m_parameters.at(uniform.m_name);
			switch (uniform.m_binding)
			{
			case MShaderUniform::Binding::ConstantBuffer:
			{
				auto& bytes = material.m_parameterBytes;
				bytes.resize(std::max(bytes.size(), size_t(uniform.m_offset) + 16), 0);
				void const* data = nullptr;
				switch (value.GetType())
				{
				case Variant::Type::Int: data = &value.As<int>(); break;
				case Variant::Type::Float: data = &value.As<float>(); break;
				case Variant::Type::Vector2: data = &value.As<Vector2>(); break;
				case Variant::Type::Vector3: data = &value.As<Vector3>(); break;
				case Variant::Type::Vector4: data = &value.As<Vector4>(); break;
				case Variant::Type::Color: data = &value.As<Color>(); break;
				default: break;
				}
				if (data != nullptr)
				{
					std::memcpy(bytes.data() + uniform.m_offset, data, uniform.m_byteSize);
				}
				break;
			}
			case MShaderUniform::Binding::ModelColor:
				material.m_tint = value.As<Color>();
				break;
			case MShaderUniform::Binding::Texture:
			{
				auto* texture = dynamic_cast<TextureResource*>(value.As<Object*>());
				material.m_textures.push_back({uniform.m_textureSlot,
					texture != nullptr ? texture->GetTextureRID() : RID::Invalid, resource.m_samplerMode});
				break;
			}
			}
		}
	}
	return resource.m_materialRID;
}

RID RenderServer::RegisterVertexBuffer(VertexBuffer* vertexBuffer)
{
	RID               vertexBufferRID = m_vertexBufferOwner.CreateRID();
	VertexBufferData* data            = m_vertexBufferOwner.GetOrNull(vertexBufferRID);
	data->m_vertexBuffer              = vertexBuffer;

	return vertexBufferRID;
}

void RenderServer::FreeVertexBuffer(RID vertexBuffer)
{
	VertexBufferData* data = m_vertexBufferOwner.GetOrNull(vertexBuffer);
	if (data == nullptr)
	{
		return;
	}

	delete data->m_vertexBuffer;
	data->m_vertexBuffer = nullptr;

	m_vertexBufferOwner.Free(vertexBuffer);
}

RID RenderServer::RegisterIndexBuffer(IndexBuffer* indexBuffer)
{
	RID              indexBufferRID = m_indexBufferOwner.CreateRID();
	IndexBufferData* data           = m_indexBufferOwner.GetOrNull(indexBufferRID);
	data->m_indexBuffer             = indexBuffer;

	return indexBufferRID;
}

void RenderServer::FreeIndexBuffer(RID indexBuffer)
{
	IndexBufferData* data = m_indexBufferOwner.GetOrNull(indexBuffer);
	if (data == nullptr)
	{
		return;
	}

	delete data->m_indexBuffer;
	data->m_indexBuffer = nullptr;

	m_indexBufferOwner.Free(indexBuffer);
}

bool RenderServer::PrepareMeshData(MeshData& data, MeshResource const& meshResource)
{
	// 1) Nothing can be uploaded while the Backend is down.
	// 2) A refresh must not keep the GPU buffers of the previous upload alive.
	if (!m_started)
	{
		return false;
	}

	FreeVertexBuffer(data.m_vertexBufferRID);
	FreeIndexBuffer(data.m_indexBufferRID);
	data.m_vertexBufferRID  = RID::Invalid;
	data.m_indexBufferRID   = RID::Invalid;
	data.m_materialResource = meshResource.m_materialResource;

	if (meshResource.IsEmpty())
	{
		return false;
	}

	VertexBuffer* vertexBuffer = m_renderBackend->CreateVertexBuffer(
		meshResource.m_vertices.data(),
		meshResource.m_vertexCount * meshResource.m_vertexStride,
		meshResource.m_vertexStride);

	if (vertexBuffer == nullptr)
	{
		return false;
	}

	data.m_vertexBufferRID = RegisterVertexBuffer(vertexBuffer);

	IndexBuffer* indexBuffer = m_renderBackend->CreateIndexBuffer(
		meshResource.m_indices.data(),
		meshResource.m_indexCount * meshResource.m_indexStride,
		meshResource.m_indexStride);

	if (indexBuffer == nullptr)
	{
		FreeVertexBuffer(data.m_vertexBufferRID);
		data.m_vertexBufferRID = RID::Invalid;
		return false;
	}

	data.m_indexBufferRID = RegisterIndexBuffer(indexBuffer);

	return true;
}

RID RenderServer::MeshCreate(MeshResource const& meshResource)
{
	if (!m_started)
	{
		return RID::Invalid;
	}

	RID       meshRID = m_meshOwner.CreateRID();
	MeshData* data    = m_meshOwner.GetOrNull(meshRID);

	if (!PrepareMeshData(*data, meshResource))
	{
		m_meshOwner.Free(meshRID);
		return RID::Invalid;
	}

	return meshRID;
}

void RenderServer::MeshRefresh(RID mesh, MeshResource const& meshResource)
{
	MeshData* data = m_meshOwner.GetOrNull(mesh);
	if (data != nullptr)
	{
		PrepareMeshData(*data, meshResource);
	}
}

void RenderServer::MeshFree(RID mesh)
{
	MeshData* data = m_meshOwner.GetOrNull(mesh);
	if (data == nullptr)
	{
		return;
	}

	// 1) Every instance that points at this Mesh RID loses its Base.
	// 2) The switch keeps other Base types untouched when they are added later.
	for (RID rid : m_instanceOwner.GetRIDList())
	{
		Instance3D* instance = m_instanceOwner.GetOrNull(rid);
		switch (instance->m_baseType)
		{
		case Instance3DBaseType::Mesh:
			if (instance->m_base == mesh)
			{
				instance->m_base     = RID::Invalid;
				instance->m_baseType = Instance3DBaseType::None;
			}

			break;
		case Instance3DBaseType::None:
		default:
			break;
		}
	}

	// 3) The GPU buffers belong to this registration, so they are released with it.
	FreeVertexBuffer(data->m_vertexBufferRID);
	FreeIndexBuffer(data->m_indexBufferRID);
	data->m_vertexBufferRID = RID::Invalid;
	data->m_indexBufferRID  = RID::Invalid;

	m_meshOwner.Free(mesh);
}

RID RenderServer::TextureCreate(TextureResource const& resource)
{
	if (!m_started || resource.IsEmpty())
	{
		return RID::Invalid;
	}
	return CreateGPUTexture(resource.GetName().ToUtf8().c_str(), resource.GetDimensions(),
		resource.GetChannels(), resource.GetImage()->GetRawData());
}

bool RenderServer::TextureRefresh(RID texture, TextureResource const& resource)
{
	auto* target = m_textureOwner.GetOrNull(texture);
	if (target == nullptr)
	{
		return false;
	}
	RID replacement = TextureCreate(resource);
	auto* source = m_textureOwner.GetOrNull(replacement);
	if (source != nullptr)
	{
		target->Swap(*source);
		TextureFree(replacement);
		return true;
	}
	return false;
}

void RenderServer::TextureFree(RID texture)
{
	m_textureOwner.Free(texture);
}

RID RenderServer::TextureCreateRenderTarget(char const* name, IntVec2 dimensions)
{
	if (!m_started || dimensions.x <= 0 || dimensions.y <= 0)
	{
		return RID::Invalid;
	}

	return CreateRenderTargetTexture(name, dimensions);
}

RID RenderServer::ScenarioCreate()
{
	return m_scenarioOwner.CreateRID();
}

void RenderServer::ScenarioFree(RID scenario)
{
	if (m_scenarioOwner.GetOrNull(scenario) == nullptr)
	{
		return;
	}

	for (RID rid : m_instanceOwner.GetRIDList())
	{
		Instance3D* instance = m_instanceOwner.GetOrNull(rid);
		if (instance->m_scenario == scenario)
		{
			instance->m_scenario = RID::Invalid;
		}
	}

	for (RID rid : m_viewportOwner.GetRIDList())
	{
		ViewportData* viewport = m_viewportOwner.GetOrNull(rid);
		if (viewport->m_render3D.m_scenario == scenario)
		{
			viewport->m_render3D.m_scenario = RID::Invalid;
		}
	}

	m_scenarioOwner.Free(scenario);
}

void RenderServer::Instance3DSetBase(RID instance, RID base)
{
	Instance3D* data = m_instanceOwner.GetOrNull(instance);
	if (data == nullptr)
	{
		return;
	}

	// A Base RID defines the instance type only while its owner still holds the RID.
	Instance3DBaseType baseType = Instance3DBaseType::None;
	if (base != RID::Invalid && m_meshOwner.GetOrNull(base) != nullptr)
	{
		baseType = Instance3DBaseType::Mesh;
	}
	else if (base != RID::Invalid && m_lightOwner.GetOrNull(base) != nullptr)
	{
		baseType = Instance3DBaseType::Light;
	}

	switch (baseType)
	{
	case Instance3DBaseType::Mesh:
	case Instance3DBaseType::Light:
		data->m_base = base;
		break;
	case Instance3DBaseType::None:
	default:
		data->m_base = RID::Invalid;
		break;
	}

	data->m_baseType = baseType;
}

void RenderServer::Instance3DSetScenario(RID instance, RID scenario)
{
	Instance3D* data = m_instanceOwner.GetOrNull(instance);
	if (data == nullptr)
	{
		return;
	}

	if (scenario != RID::Invalid && m_scenarioOwner.GetOrNull(scenario) == nullptr)
	{
		return;
	}

	// 1) Leave the previous Scenario list.
	// 2) Join the new one so Render() visits this instance again.
	ScenarioData* oldScenarioData = m_scenarioOwner.GetOrNull(data->m_scenario);
	if (oldScenarioData != nullptr)
	{
		auto const foundInstance =
			std::find(oldScenarioData->m_instances.begin(), oldScenarioData->m_instances.end(), instance);
		if (foundInstance != oldScenarioData->m_instances.end())
		{
			oldScenarioData->m_instances.erase(foundInstance);
		}
	}

	data->m_scenario = scenario;

	ScenarioData* newScenarioData = m_scenarioOwner.GetOrNull(scenario);
	if (newScenarioData != nullptr)
	{
		newScenarioData->m_instances.push_back(instance);
	}
}

void RenderServer::ViewportSetScenario(RID viewport, RID scenario)
{
	ViewportData* data = m_viewportOwner.GetOrNull(viewport);
	if (data == nullptr)
	{
		return;
	}

	if (scenario != RID::Invalid && m_scenarioOwner.GetOrNull(scenario) == nullptr)
	{
		return;
	}

	data->m_render3D.m_scenario = scenario;
}

void RenderServer::ViewportSetPresentToScreen(RID viewport, bool presentToScreen)
{
	ViewportData* data = m_viewportOwner.GetOrNull(viewport);
	if (data != nullptr)
	{
		data->m_presentToScreen = presentToScreen;
	}
}

void RenderServer::CanvasItemSetChildrenClip(RID item, bool enabled, Vector2 const& size)
{
	if (CanvasItemData* data = m_canvasItemOwner.GetOrNull(item))
	{
		data->m_clipChildren     = enabled;
		data->m_childrenClipSize = size;
	}
}

void RenderServer::CanvasItemAddViewportRect(RID item, RID viewport, Rect2 const& rect)
{
	if (CanvasItemData* data = m_canvasItemOwner.GetOrNull(item))
	{
		if (data->m_viewport == viewport)
		{
			return;
		}

		auto* command            = new CanvasItemData::CommandRect();
		command->rect            = rect;
		command->viewportTexture = viewport;
		data->m_commands.push_back(command);
	}
}

void RenderServer::MeshSetMaterial(RID mesh, Ref<MaterialResource> const& material)
{
	ERR_FAIL_COND_MSG(
		material.IsValid() && dynamic_cast<StandardMaterial2D*>(material.Get()) != nullptr,
		"3D geometry cannot use a StandardMaterial2D.");
	if (MeshData* data = m_meshOwner.GetOrNull(mesh))
	{
		data->m_materialResource = material;
	}
}

void RenderServer::Instance3DSetMaterialOverride(RID instance, Ref<MaterialResource> const& material)
{
	ERR_FAIL_COND_MSG(
		material.IsValid() && dynamic_cast<StandardMaterial2D*>(material.Get()) != nullptr,
		"3D geometry cannot use a StandardMaterial2D.");
	if (Instance3D* data = m_instanceOwner.GetOrNull(instance))
	{
		data->m_materialOverride = material;
	}
}

ShaderData* ResolveShader(RID shader)
{
	return g_engine != nullptr && g_engine->m_renderServer != nullptr
		? g_engine->m_renderServer->GetShaderData(shader) : nullptr;
}

Ref<ShaderResource> RenderServer::GetDefaultUnlitShaderResource() const
{
	return m_defaultUnlit;
}

Ref<ShaderResource> RenderServer::GetDefaultLitShaderResource() const
{
	return m_defaultLit;
}

Ref<MaterialResource> RenderServer::GetDefaultMaterialResource() const
{
	return m_defaultMaterial;
}

TextureData* ResolveTexture(RID texture)
{
	return g_engine != nullptr && g_engine->m_renderServer != nullptr
		? g_engine->m_renderServer->GetTextureData(texture) : nullptr;
}


void RenderServer::PrepareLightConstants(ViewportData const* viewport)
{
	// 1) The shaders read their lights from one constant buffer, so the collected lights are copied in here.
	// 2) Positional lights land in the omni or the spot array depending on their LightData::m_type.
	LightConstants lightConstants = {};

	Viewport3DData::LightInstance const& directionalLight = viewport->m_render3D.m_directionalLight;
	if (directionalLight.m_instance != nullptr)
	{
		GPUDirectionalLight& gpuLight = lightConstants.m_directionalLight;

		gpuLight.m_direction = directionalLight.m_instance->m_transform.GetIBasis3D().GetNormalized();
		gpuLight.m_intensity = directionalLight.m_lightData->m_intensity;
		gpuLight.m_color     = Vector3(
			directionalLight.m_lightData->m_color.r,
			directionalLight.m_lightData->m_color.g,
			directionalLight.m_lightData->m_color.b);
	}

	for (Viewport3DData::LightInstance const& lightInstance : viewport->m_render3D.m_pointLights)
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
			gpuLight.m_color           = Vector3(lightData.m_color.r, lightData.m_color.g, lightData.m_color.b);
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
		gpuLight.m_color       = Vector3(lightData.m_color.r, lightData.m_color.g, lightData.m_color.b);
		gpuLight.m_intensity   = lightData.m_intensity;
		gpuLight.m_attenuation = lightData.m_attenuation;
	}

	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Light, lightConstants);
}

void RenderServer::ExecuteRenderRequest(RenderRequest const& request)
{
	MaterialData* material = GetMaterialData(request.m_material);
	if (material == nullptr)
	{
		return;
	}

	if (!m_renderBackend->BindMaterial(
		*material, request.m_textureOverrides,
		m_defaultWhiteTexture, m_defaultNormalTexture, m_defaultSGETexture))
	{
		return;
	}

	ModelConstants modelData;
	modelData.m_modelToWorld = request.m_modelToWorld;
	modelData.m_modelColor[0] = material->m_tint.r;
	modelData.m_modelColor[1] = material->m_tint.g;
	modelData.m_modelColor[2] = material->m_tint.b;
	modelData.m_modelColor[3] = material->m_tint.a;
	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Model, modelData);

	if (request.m_indexBuffer != nullptr)
	{
		m_renderBackend->DrawIndexedVertexBuffer(request.m_vertexBuffer, request.m_indexBuffer);
	}
	else if (request.m_vertexBuffer != nullptr)
	{
		m_renderBackend->DrawVertexBuffer(request.m_vertexBuffer);
	}
}

void RenderServer::ResizeViewport(ViewportData* viewport, IntVec2 dimensions)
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
	refresh(viewport->m_render3D.m_sceneColorTexture, "SceneColor");
	refresh(viewport->m_render3D.m_sceneDepthTexture, "SceneDepth", true);
	refresh(viewport->m_render3D.m_sceneNormalTexture, "SceneNormal");
	// refresh(viewport->m_render3D.m_pingTexture, "Ping");
	// refresh(viewport->m_render3D.m_pongTexture, "Pong");

	m_renderBackend->ClearRenderTarget(viewport->m_render3D.m_sceneNormalTexture, Color(128.f / 255.f, 128.f / 255.f, 128.f / 255.f, 1.f));
	m_renderBackend->ClearDepthStencil(viewport->m_render3D.m_sceneDepthTexture);
}

void RenderServer::DestroyViewportResources(ViewportData* viewport)
{
	if (viewport == nullptr)
	{
		return;
	}

	// Keep destruction centralized so every raw pointer is cleared immediately.
	RID* textures[] = {
		&viewport->m_viewportOutputTexture, &viewport->m_render3D.m_sceneColorTexture, &viewport->m_render3D.m_sceneDepthTexture,
		&viewport->m_render3D.m_sceneNormalTexture,    &viewport->m_render3D.m_pingTexture,       &viewport->m_render3D.m_pongTexture,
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

void RenderServer::ClearSceneTargets(ViewportData* viewport)
{
	if (viewport == nullptr)
	{
		return;
	}

	m_renderBackend->ClearRenderTarget(viewport->m_viewportOutputTexture, viewport->m_clearColor);
	m_renderBackend->ClearRenderTarget(viewport->m_render3D.m_sceneColorTexture, viewport->m_clearColor);
	m_renderBackend->ClearRenderTarget(viewport->m_render3D.m_sceneNormalTexture, Color(128.f / 255.f, 128.f / 255.f, 128.f / 255.f, 1.f));
	m_renderBackend->ClearDepthStencil(viewport->m_render3D.m_sceneDepthTexture);
}

void RenderServer::CopyTextureToBackBuffer(RID colorTexture)
{
	if (!colorTexture.IsValid())
	{
		return;
	}
	m_renderBackend->UnbindAllShaderResourceViews();
	m_renderBackend->BindBackBuffer();
	m_renderBackend->SetViewport(g_engine->m_windowSystem->GetClientDimensions());
	m_renderBackend->BindPostProcessInputs(colorTexture, m_defaultWhiteTexture, m_defaultNormalTexture);
	RID copyShader = m_copyShader;
	m_renderBackend->DrawFullscreenTriangle(copyShader, L"FinalCopyToBackBuffer");
	m_renderBackend->UnbindAllShaderResourceViews();
}

RID RenderServer::CreateRenderTargetTexture(char const* name, IntVec2 dimensions)
{
	return TextureRegister(m_renderBackend->CreateRenderTargetTexture(name, dimensions));
}

RID RenderServer::CreateDepthStencilTexture(char const* name, IntVec2 dimensions)
{
	return TextureRegister(m_renderBackend->CreateDepthStencilTexture(name, dimensions));
}

void RenderServer::CopySceneColorToOutput(ViewportData const* viewport)
{
	m_renderBackend->UnbindAllShaderResourceViews();
	m_renderBackend->BindRenderTarget(viewport->m_viewportOutputTexture);
	m_renderBackend->SetViewport(viewport->m_outputResolution, viewport->m_outputRect.m_mins);
	m_renderBackend->BindPostProcessInputs(viewport->m_render3D.m_sceneColorTexture, m_defaultWhiteTexture, m_defaultNormalTexture);
	m_renderBackend->DrawFullscreenTriangle(m_copyShader, L"CopySceneColorToOutput");
	m_renderBackend->UnbindAllShaderResourceViews();
}

void RenderServer::RenderViewport(ViewportData* viewport, CameraData* camera)
{
	if (viewport == nullptr || !viewport->m_viewportOutputTexture.IsValid())
	{
		return;
	}

	DebugGizmos::PrepareRenderRequests();
	if (camera != nullptr)
	{
		for (auto& requests : viewport->m_renderRequests)
		{
			std::stable_sort(requests.begin(), requests.end(), [](RenderRequest const& a, RenderRequest const& b)
			{
				return a.m_renderPriority < b.m_renderPriority;
			});
		}

		PrepareLightConstants(viewport);
		m_render3D->Render(viewport, *camera);
		CopySceneColorToOutput(viewport);
		m_render3D->RenderOverlay(viewport, *camera);
	}

	m_render2D->Render(viewport);
}
