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
#include "MingEngine/Engine/Render/IndexBuffer.hpp"
#include "MingEngine/Engine/Render/ConstantBuffer.hpp"
#include "MingEngine/Engine/Render/RenderBackend.hpp"
#include "MingEngine/Engine/Render/RenderPipeline.hpp"
#include "MingEngine/Engine/Render/RenderFeature.hpp"
#include "MingEngine/Engine/Render/VertexBuffer.hpp"
#include "MingEngine/Engine/Window/WindowSystem.hpp"

#include "MingEngine/Core/Clock.hpp"
#include "MingEngine/Core/StringUtils.hpp"
#include "MingEngine/Engine/Render/BuiltinShaders.hpp"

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
}

namespace
{
void UploadCanvasGeometry(RenderBackend& backend, CanvasItemData::Command& command,
	std::vector<Vertex> const& vertices, std::vector<unsigned int> const& indices)
{
	command.hasGeometry = !vertices.empty();
	if (command.hasGeometry)
	{
		unsigned int const byteSize = static_cast<unsigned int>(vertices.size() * sizeof(Vertex));
		if (command.vertexBuffer == nullptr)
		{
			command.vertexBuffer = backend.CreateVertexBuffer(byteSize, sizeof(Vertex));
		}
		else if (command.vertexBuffer->GetSize() != byteSize)
		{
			command.vertexBuffer->Resize(byteSize);
		}
		backend.CopyCPUToGPU(vertices.data(), byteSize, command.vertexBuffer);
		if (!indices.empty() && (command.indexBuffer == nullptr || command.uploadedIndices != indices))
		{
			unsigned int const indexBytes = static_cast<unsigned int>(indices.size() * sizeof(unsigned int));
			if (command.indexBuffer == nullptr)
			{
				command.indexBuffer = backend.CreateIndexBuffer(indexBytes);
			}
			else if (command.indexBuffer->GetSize() != indexBytes)
			{
				command.indexBuffer->Resize(indexBytes);
			}
			backend.CopyCPUToGPU(indices.data(), indexBytes, command.indexBuffer);
		}
		command.uploadedIndices = indices;
	}
	command.isDirty = false;
}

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
	m_renderBackend    = MemNew<RenderBackend>(config);
	m_renderPipeline3D = MemNew<RenderPipeline>();
	m_renderPipeline2D = MemNew<RenderPipeline>();
}

RenderServer::~RenderServer()
{
	Shutdown();
	MemDelete(m_renderPipeline3D);
	MemDelete(m_renderPipeline2D);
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
	CreateDefaultResources();

	m_renderPipeline3D->AddFeature(MemNew<SceneRenderFeature>());
	m_renderPipeline2D->AddFeature(MemNew<UIRenderFeature>());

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

	m_graph.Reset();
	for (RID viewport : m_storage.m_viewportOwner.GetRIDList())
	{
		for (auto& requests : m_storage.m_viewportOwner.GetOrNull(viewport)->m_renderRequests)
		{
			requests.clear();
		}
	}

	// 1) Release registrations that retain resource references before the resources themselves.
	for (RID viewport : m_storage.m_viewportOwner.GetRIDList())
	{
		ViewportFree(viewport);
	}
	for (RID item : m_storage.m_canvasItemOwner.GetRIDList())
	{
		CanvasItemFree(item);
	}
	for (RID layer : m_storage.m_canvasLayerOwner.GetRIDList())
	{
		CanvasLayerFree(layer);
	}
	for (RID instance : m_storage.m_instanceOwner.GetRIDList())
	{
		Instance3DFree(instance);
	}
	for (RID scenario : m_storage.m_scenarioOwner.GetRIDList())
	{
		ScenarioFree(scenario);
	}
	for (RID camera : m_storage.m_cameraOwner.GetRIDList())
	{
		CameraFree(camera);
	}
	for (RID mesh : m_storage.m_meshOwner.GetRIDList())
	{
		MeshFree(mesh);
	}
	for (RID material : m_storage.m_materialOwner.GetRIDList())
	{
		MaterialFree(material);
	}
	ReleaseDefaultResources();

	// 2) Release remaining GPU resources while the Backend is still alive.
	for (RID light : m_storage.m_lightOwner.GetRIDList())
	{
		LightFree(light);
	}
	for (RID texture : m_storage.m_textureOwner.GetRIDList())
	{
		TextureFree(texture);
	}
	for (RID buffer : m_storage.m_vertexBufferOwner.GetRIDList())
	{
		FreeVertexBuffer(buffer);
	}
	for (RID buffer : m_storage.m_indexBufferOwner.GetRIDList())
	{
		FreeIndexBuffer(buffer);
	}
	for (RID shader : m_storage.m_shaderOwner.GetRIDList())
	{
		ShaderFree(shader);
	}
	m_storage.m_materialSources.clear();
	m_storage.m_transientMaterials.clear();
	m_renderBackend->Shutdown();
	m_started = false;
}

void RenderServer::BeginFrame()
{
	if (m_renderBackend == nullptr)
	{
		return;
	}

	m_renderBackend->BeginFrame();
	Clock*         clock = &Clock::GetSystemClock();
	FrameConstants frame = {};
	frame.m_time         = static_cast<float>(clock->GetTotalSeconds());
	frame.m_deltaSeconds = static_cast<float>(clock->GetDeltaSeconds());
	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Frame, frame);
}

void RenderServer::EndFrame()
{
	if (m_renderBackend == nullptr)
	{
		return;
	}

	m_renderBackend->EndFrame();
	for (RID material : m_storage.m_transientMaterials)
	{
		MaterialFree(material);
	}
	m_storage.m_transientMaterials.clear();
}

RID RenderServer::ViewportCreate()
{
	return m_storage.m_viewportOwner.CreateRID();
}

void RenderServer::ViewportFree(RID viewport)
{
	ViewportData* viewportData = m_storage.m_viewportOwner.GetOrNull(viewport);
	if (viewportData == nullptr)
	{
		return;
	}

	for (RID itemRID : m_storage.m_canvasItemOwner.GetRIDList())
	{
		CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(itemRID);
		if (item != nullptr && item->m_viewport == viewport)
		{
			CanvasItemSetViewport(itemRID, RID::Invalid);
		}
	}

	for (RID layerRID : viewportData->m_render2D.m_canvasLayers)
	{
		CanvasLayerData* layer = m_storage.m_canvasLayerOwner.GetOrNull(layerRID);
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

	m_storage.m_viewportOwner.Free(viewport);
}

void RenderServer::ViewportSetActive(RID viewport, bool active)
{
	ViewportData* viewportData = m_storage.m_viewportOwner.GetOrNull(viewport);
	if (viewportData != nullptr)
	{
		viewportData->m_active = active;
	}
}

void RenderServer::ViewportSetClearColor(RID viewport, Color color)
{
	if (ViewportData* data = m_storage.m_viewportOwner.GetOrNull(viewport))
	{
		data->m_clearColor = color;
	}
}

void RenderServer::ViewportSetResolution(RID viewport, IntVec2 size)
{
	ViewportData* viewportData = m_storage.m_viewportOwner.GetOrNull(viewport);
	if (viewportData == nullptr || size.x <= 0 || size.y <= 0 || viewportData->m_outputResolution == size)
	{
		return;
	}

	// Resize rebuilds every render target owned by this Viewport.
	ResizeViewport(viewportData, size);
}

void RenderServer::ViewportSetPostProcessChain(RID viewport, PostProcessChain const& chain)
{
	if (ViewportData* data = m_storage.m_viewportOwner.GetOrNull(viewport))
	{
		data->m_render3D.m_postProcessChain = chain;
	}
}

void RenderServer::ViewportSetCamera(RID viewport, RID camera)
{
	ViewportData* viewportData = m_storage.m_viewportOwner.GetOrNull(viewport);
	if (viewportData != nullptr)
	{
		viewportData->m_render3D.m_camera = camera;
	}
}

void RenderServer::ViewportFreeCamera(RID viewport, RID camera)
{
	ViewportData* viewportData = m_storage.m_viewportOwner.GetOrNull(viewport);

	// Only the camera that is currently bound clears itself, so another camera's
	// binding survives when a different camera leaves the tree.
	if (viewportData != nullptr && viewportData->m_render3D.m_camera == camera)
	{
		viewportData->m_render3D.m_camera = RID::Invalid;
	}
}

RID RenderServer::ViewportGetTexture(RID viewport) const
{
	ViewportData const* viewportData = m_storage.m_viewportOwner.GetOrNull(viewport);
	return viewportData != nullptr ? viewportData->m_viewportOutputTexture : RID::Invalid;
}

RID RenderServer::LightCreate(LightType type)
{
	LightData light;
	light.m_type = type;
	return m_storage.m_lightOwner.CreateRID(light);
}

void RenderServer::LightFree(RID rid)
{
	if (m_storage.m_lightOwner.GetOrNull(rid) == nullptr)
	{
		return;
	}

	// 1) Detach every instance before releasing its light data.
	for (RID instanceRID : m_storage.m_instanceOwner.GetRIDList())
	{
		Instance3D* instance = m_storage.m_instanceOwner.GetOrNull(instanceRID);
		if (instance->m_baseType == Instance3DBaseType::Light && instance->m_base == rid)
		{
			Instance3DSetBase(instanceRID, RID::Invalid);
		}
	}

	// 2) Release the light independently of its instances.
	m_storage.m_lightOwner.Free(rid);
}

void RenderServer::LightSetColor(RID rid, Color const& color)
{
	LightData* light = m_storage.m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_color = color;
	}
}

void RenderServer::LightSetIntensity(RID rid, float intensity)
{
	LightData* light = m_storage.m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_intensity = intensity;
	}
}

void RenderServer::LightSetRange(RID rid, float range)
{
	LightData* light = m_storage.m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_range = range;
	}
}

void RenderServer::LightSetAttenuation(RID rid, float attenuation)
{
	LightData* light = m_storage.m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_attenuation = attenuation;
	}
}

void RenderServer::LightSetSpotAngle(RID rid, float angle)
{
	LightData* light = m_storage.m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_spotAngle = angle;
	}
}

void RenderServer::LightSetSpotAttenuation(RID rid, float attenuation)
{
	LightData* light = m_storage.m_lightOwner.GetOrNull(rid);
	if (light != nullptr)
	{
		light->m_spotAttenuation = attenuation;
	}
}

RID RenderServer::CameraCreate()
{
	return m_storage.m_cameraOwner.CreateRID();
}

void RenderServer::CameraFree(RID camera)
{
	if (m_storage.m_cameraOwner.GetOrNull(camera) == nullptr)
	{
		return;
	}

	// 1) Detach every Viewport that still renders with this camera.
	for (RID viewportRID : m_storage.m_viewportOwner.GetRIDList())
	{
		ViewportData* viewportData = m_storage.m_viewportOwner.GetOrNull(viewportRID);
		if (viewportData != nullptr && viewportData->m_render3D.m_camera == camera)
		{
			viewportData->m_render3D.m_camera = RID::Invalid;
		}
	}

	// 2) Release the camera independently of its viewports.
	m_storage.m_cameraOwner.Free(camera);
}

void RenderServer::CameraSetTransform(RID camera, Matrix4x4 const& cameraToWorld)
{
	CameraData* cameraData = m_storage.m_cameraOwner.GetOrNull(camera);
	if (cameraData != nullptr)
	{
		cameraData->m_cameraToWorld = cameraToWorld;
	}
}

void RenderServer::CameraSetPerspective(RID camera, float fovDegrees, float nearZ, float farZ)
{
	CameraData* cameraData = m_storage.m_cameraOwner.GetOrNull(camera);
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
	CameraData* cameraData = m_storage.m_cameraOwner.GetOrNull(camera);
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

		ViewportData* data = m_storage.m_viewportOwner.GetOrNull(viewportRID);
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
		for (RID itemRID : m_storage.m_canvasItemOwner.GetRIDList())
		{
			CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(itemRID);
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

		RenderViewport(data);

		completed.push_back(viewportRID);
	};

	for (RID viewport : m_storage.m_viewportOwner.GetRIDList())
	{
		render(viewport);
	}
}

void RenderServer::PrepareCanvasLayerRequests(RID layer, RID viewport, ViewportData* viewportData)
{
	CanvasLayerData* layerData = m_storage.m_canvasLayerOwner.GetOrNull(layer);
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
	RID            itemRID,
	RID            viewport,
	ViewportData*  viewportData,
	Vector2 const& parentPosition,
	AABB2 const*   parentClip,
	TextureFilter  parentFilter,
	TextureRepeat  parentRepeat)
{
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(itemRID);
	if (item == nullptr || item->m_viewport != viewport || !item->m_visible)
	{
		return;
	}

	Vector2 const     position = parentPosition + item->m_position;
	MaterialResource* material =
		item->m_material.IsValid() ? item->m_material.Get() : m_storage.m_defaultMaterial2D.Get();
	TextureFilter filter       = item->m_textureFilter != TextureFilter::Inherit ? item->m_textureFilter : parentFilter;
	TextureRepeat repeat       = item->m_textureRepeat != TextureRepeat::Inherit ? item->m_textureRepeat : parentRepeat;
	auto          baseMaterial = PrepareMaterial(*material);

	AABB2 clip;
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

	bool const hasClip = parentClip != nullptr;
	if (!item->m_geometryStateValid || item->m_cachedPosition != position || item->m_cachedHasClip != hasClip
		|| (hasClip && !(item->m_cachedClip == *parentClip)))
	{
		for (CanvasItemData::Command* command : item->m_commands)
		{
			command->isDirty = true;
		}
		item->m_cachedPosition = position;
		item->m_cachedHasClip = hasClip;
		if (hasClip)
		{
			item->m_cachedClip = *parentClip;
		}
		item->m_geometryStateValid = true;
	}

	auto submit = [&](CanvasItemData::Command* command, RID texture, SamplerMode sampler)
	{
		if (!command->hasGeometry)
		{
			return;
		}
		RenderRequest request;
		request.m_pass = RenderRequestPass::UI;
		request.m_vertexBuffer = command->vertexBuffer;
		request.m_indexBuffer = command->uploadedIndices.empty() ? nullptr : command->indexBuffer;
		request.m_material = baseMaterial;
		request.m_canvas = CanvasDrawData{texture, sampler};
		viewportData->m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)].push_back(request);
	};
	auto getSampler = [&](RID texture)
	{
		if (!texture.IsValid())
		{
			return SamplerMode::POINT_CLAMP;
		}
		SamplerMode const sampler = material->m_samplerMode;
		bool const nearest = filter == TextureFilter::Inherit
			? sampler == SamplerMode::POINT_CLAMP || sampler == SamplerMode::POINT_WRAP
			: filter == TextureFilter::Nearest;
		bool const wrap = repeat == TextureRepeat::Inherit
			? sampler == SamplerMode::POINT_WRAP || sampler == SamplerMode::BILINEAR_WRAP
			: repeat == TextureRepeat::Enabled;
		return nearest ? (wrap ? SamplerMode::POINT_WRAP : SamplerMode::POINT_CLAMP)
			: (wrap ? SamplerMode::BILINEAR_WRAP : SamplerMode::BILINEAR_CLAMP);
	};

	if (!item->m_commands.empty())
	{
		for (CanvasItemData::Command* command : item->m_commands)
		{
			if (command->type == CanvasItemData::Command::TYPE_TRIANGLES)
			{
				auto* triangles = static_cast<CanvasItemData::CommandTriangles*>(command);
				RID const texture = triangles->texture.IsValid() ? triangles->texture->GetTextureRID() : RID::Invalid;
				if (triangles->texture.IsValid() && GetTextureData(texture) == nullptr)
				{
					continue;
				}
				if (command->isDirty)
				{
					std::vector<Vertex> vertices;
					std::vector<unsigned int> indices = triangles->indices;
					if (!indices.empty() && parentClip != nullptr)
					{
						std::vector<Vertex> expanded;
						expanded.reserve(indices.size());
						for (unsigned int index : indices)
						{
							expanded.push_back(triangles->vertices[index]);
						}
						vertices = PrepareCanvasTriangles(expanded, position, parentClip);
						indices.resize(vertices.size());
						for (size_t index = 0; index < indices.size(); ++index)
						{
							indices[index] = static_cast<unsigned int>(index);
						}
					}
					else
					{
						vertices = PrepareCanvasTriangles(triangles->vertices, position, parentClip);
					}
					UploadCanvasGeometry(*m_renderBackend, *command, vertices, indices);
				}
				submit(command, texture, getSampler(texture));
				continue;
			}

			auto* rectCommand = static_cast<CanvasItemData::CommandRect*>(command);

			Rect2 const& rect    = rectCommand->rect;
			Vector2      uvMin   = Vector2::Zero;
			Vector2      uvMax   = Vector2::One;
			RID          texture = RID::Invalid;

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
				TextureData* textureData = m_storage.m_textureOwner.GetOrNull(rectCommand->texture);
				if (textureData == nullptr || textureData->m_texture == nullptr)
				{
					continue;
				}

				texture = rectCommand->texture;
			}

			IntVec2 const textureSize = texture.IsValid() ? GetTextureData(texture)->GetDimensions() : IntVec2::Zero;
			if (rectCommand->cachedTextureSize != textureSize)
			{
				command->isDirty = true;
				rectCommand->cachedTextureSize = textureSize;
			}
			if (!command->isDirty)
			{
				submit(command, texture, getSampler(texture));
				continue;
			}

			if (rectCommand->texture.IsValid())
			{
				TextureData* textureData = GetTextureData(texture);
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
					command->hasGeometry = false;
					command->isDirty = false;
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

			UploadCanvasGeometry(*m_renderBackend, *command, std::vector<Vertex>(std::begin(vertices), std::end(vertices)), {});
			submit(command, texture, getSampler(texture));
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

RID RenderServer::CreateShader(
	std::string const& name, std::string const& source, std::string const& sourcePath, ShaderConfig config)
{
	ShaderData* shader = m_renderBackend->CreateShader(name, source, sourcePath);
	if (shader == nullptr)
	{
		return RID::Invalid;
	}
	config.m_name    = name;
	shader->m_config = std::move(config);
	RID rid          = m_storage.m_shaderOwner.CreateRID();
	m_storage.m_shaderOwner.GetOrNull(rid)->Swap(*shader);
	delete shader;
	return rid;
}

ShaderData* RenderServer::GetShaderData(RID shader)
{
	return m_storage.m_shaderOwner.GetOrNull(shader);
}

TextureData* RenderServer::GetTextureData(RID texture)
{
	return m_storage.m_textureOwner.GetOrNull(texture);
}

RID RenderServer::TextureRegister(TextureData* texture)
{
	if (texture == nullptr)
	{
		return RID::Invalid;
	}
	RID rid = m_storage.m_textureOwner.CreateRID();
	m_storage.m_textureOwner.GetOrNull(rid)->Swap(*texture);
	delete texture;
	return rid;
}

void RenderServer::ShaderFree(RID shader)
{
	m_storage.m_shaderOwner.Free(shader);
}

void RenderServer::ShaderReplace(RID shader, RID replacement)
{
	ShaderData* target = m_storage.m_shaderOwner.GetOrNull(shader);
	ShaderData* source = m_storage.m_shaderOwner.GetOrNull(replacement);
	if (target != nullptr && source != nullptr && shader != replacement)
	{
		target->Swap(*source);
		ShaderFree(replacement);
	}
}

RID RenderServer::CreateGPUTexture(char const* name, IntVec2 dimensions, int bytesPerTexel, uint8_t const* data)
{
	return TextureRegister(m_renderBackend->CreateGPUTexture(name, dimensions, bytesPerTexel, data));
}

VertexBuffer* RenderServer::CreateVertexBuffer(unsigned int size, unsigned int stride)
{
	return m_renderBackend->CreateVertexBuffer(size, stride);
}

VertexBuffer* RenderServer::CreateVertexBuffer(void const* data, unsigned int size, unsigned int stride)
{
	return m_renderBackend->CreateVertexBuffer(data, size, stride);
}

IndexBuffer* RenderServer::CreateIndexBuffer(void const* data, unsigned int size, unsigned int stride)
{
	return m_renderBackend->CreateIndexBuffer(data, size, stride);
}

void RenderServer::CopyCPUToGPU(void const* data, unsigned int size, VertexBuffer* buffer)
{
	m_renderBackend->CopyCPUToGPU(data, size, buffer);
}

RID RenderServer::CanvasItemCreate()
{
	return m_storage.m_canvasItemOwner.CreateRID();
}

void RenderServer::CanvasItemFree(RID rid)
{
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr)
	{
		return;
	}

	CanvasItemSetParent(rid, RID::Invalid);
	for (RID childRID : item->m_children)
	{
		CanvasItemData* child = m_storage.m_canvasItemOwner.GetOrNull(childRID);
		if (child != nullptr)
		{
			child->m_parent = RID::Invalid;
		}
	}

	m_storage.m_canvasItemOwner.Free(rid);
}

void RenderServer::CanvasItemSetViewport(RID rid, RID viewport)
{
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
	if (item != nullptr && (!viewport.IsValid() || m_storage.m_viewportOwner.GetOrNull(viewport) != nullptr))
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
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr)
	{
		return;
	}

	CanvasItemData* parentItem = m_storage.m_canvasItemOwner.GetOrNull(parent);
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

		CanvasItemData* ancestorItem = m_storage.m_canvasItemOwner.GetOrNull(ancestor);
		ancestor                     = ancestorItem != nullptr ? ancestorItem->m_parent : RID::Invalid;
	}

	if (CanvasItemData* oldParent = m_storage.m_canvasItemOwner.GetOrNull(item->m_parent))
	{
		auto& children = oldParent->m_children;
		children.erase(std::remove(children.begin(), children.end(), rid), children.end());
	}

	if (CanvasLayerData* oldLayer = m_storage.m_canvasLayerOwner.GetOrNull(item->m_layer))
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
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
	if (item != nullptr)
	{
		item->m_position = position;
	}
}

void RenderServer::CanvasItemSetTextureFilter(RID item, TextureFilter filter)
{
	if (auto* data = m_storage.m_canvasItemOwner.GetOrNull(item))
	{
		data->m_textureFilter = filter;
	}
}

void RenderServer::CanvasItemSetTextureRepeat(RID item, TextureRepeat repeat)
{
	if (auto* data = m_storage.m_canvasItemOwner.GetOrNull(item))
	{
		data->m_textureRepeat = repeat;
	}
}

void RenderServer::CanvasItemSetMaterial(RID rid, Ref<MaterialResource> const& material)
{
	ERR_FAIL_COND_MSG(
		material.IsValid() && dynamic_cast<StandardMaterial2D*>(material.Get()) == nullptr,
		"CanvasItem requires a StandardMaterial2D.");
	if (CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid))
	{
		item->m_material = material;
	}
}

void RenderServer::CanvasItemSetClip(RID rid, bool enabled, Vector2 const& size)
{
	if (CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid))
	{
		item->m_clipContents = enabled;
		item->m_clipSize     = size;
	}
}

void RenderServer::CanvasItemSetVisible(RID rid, bool visible)
{
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
	if (item != nullptr)
	{
		item->m_visible = visible;
	}
}

void RenderServer::CanvasItemClear(RID rid)
{
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
	if (item != nullptr)
	{
		item->ClearCommands();
	}
}

void RenderServer::CanvasItemAddRect(RID rid, AABB2 const& rect, Color const& color)
{
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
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
	CanvasItemAddTriangles(rid, vertices, {}, {});
}

void RenderServer::CanvasItemAddTriangles(RID rid, std::vector<Vertex> const& vertices,
	std::vector<unsigned int> const& indices, Ref<TextureResource> const& texture)
{
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
	if (item == nullptr || vertices.empty() || (indices.empty() ? vertices.size() % 3 != 0 : indices.size() % 3 != 0))
	{
		return;
	}

	for (unsigned int index : indices)
	{
		if (index >= vertices.size())
		{
			return;
		}
	}

	for (Vertex const& vertex : vertices)
	{
		if (!std::isfinite(vertex.m_position.x) || !std::isfinite(vertex.m_position.y)
			|| !std::isfinite(vertex.m_position.z) || !std::isfinite(vertex.m_uv.x) || !std::isfinite(vertex.m_uv.y))
		{
			return;
		}
	}

	auto* command     = new CanvasItemData::CommandTriangles();
	command->vertices = vertices;
	command->indices = indices;
	command->texture = texture;
	item->m_commands.push_back(command);
}

void RenderServer::CanvasItemAddTextureRect(RID rid, RID texture, Rect2 const& rect, bool isTiling, Color const& color)
{
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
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
	CanvasItemData* item = m_storage.m_canvasItemOwner.GetOrNull(rid);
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
	return m_storage.m_canvasLayerOwner.CreateRID();
}

void RenderServer::CanvasLayerFree(RID layer)
{
	CanvasLayerData* layerData = m_storage.m_canvasLayerOwner.GetOrNull(layer);
	if (layerData == nullptr)
	{
		return;
	}

	CanvasLayerSetViewport(layer, RID::Invalid);
	for (RID childRID : layerData->m_children)
	{
		CanvasItemData* child = m_storage.m_canvasItemOwner.GetOrNull(childRID);
		if (child != nullptr)
		{
			child->m_layer = RID::Invalid;
		}
	}

	m_storage.m_canvasLayerOwner.Free(layer);
}

void RenderServer::CanvasLayerSetViewport(RID layer, RID viewport)
{
	CanvasLayerData* layerData = m_storage.m_canvasLayerOwner.GetOrNull(layer);
	if (layerData == nullptr || (viewport.IsValid() && m_storage.m_viewportOwner.GetOrNull(viewport) == nullptr))
	{
		return;
	}

	if (ViewportData* oldViewport = m_storage.m_viewportOwner.GetOrNull(layerData->m_viewport))
	{
		auto& layers = oldViewport->m_render2D.m_canvasLayers;
		layers.erase(std::remove(layers.begin(), layers.end(), layer), layers.end());
	}

	layerData->m_viewport = viewport;
	if (ViewportData* newViewport = m_storage.m_viewportOwner.GetOrNull(viewport))
	{
		newViewport->m_render2D.m_canvasLayers.push_back(layer);
	}
}

void RenderServer::CanvasLayerAddChild(RID layer, RID child)
{
	CanvasLayerData* layerData = m_storage.m_canvasLayerOwner.GetOrNull(layer);
	CanvasItemData*  item      = m_storage.m_canvasItemOwner.GetOrNull(child);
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
	CanvasLayerData* layerData = m_storage.m_canvasLayerOwner.GetOrNull(layer);
	CanvasItemData*  item      = m_storage.m_canvasItemOwner.GetOrNull(child);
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
	return m_storage.m_instanceOwner.CreateRID();
}

void RenderServer::Instance3DFree(RID instance)
{
	Instance3D const* data = m_storage.m_instanceOwner.GetOrNull(instance);
	if (data == nullptr)
	{
		return;
	}

	// 1) Leave the Scenario list so Render() stops visiting this RID.
	// 2) Free the storage afterwards.
	ScenarioData* scenarioData = m_storage.m_scenarioOwner.GetOrNull(data->m_scenario);
	if (scenarioData != nullptr)
	{
		auto const foundInstance =
			std::find(scenarioData->m_instances.begin(), scenarioData->m_instances.end(), instance);
		if (foundInstance != scenarioData->m_instances.end())
		{
			scenarioData->m_instances.erase(foundInstance);
		}
	}

	m_storage.m_instanceOwner.Free(instance);
}

void RenderServer::Instance3DSetTransform(RID instance, Matrix4x4 const& transform)
{
	Instance3D* data = m_storage.m_instanceOwner.GetOrNull(instance);
	if (data != nullptr)
	{
		data->m_transform = transform;
	}
}

void RenderServer::Instance3DSetVisible(RID instance, bool visible)
{
	Instance3D* data = m_storage.m_instanceOwner.GetOrNull(instance);
	if (data != nullptr)
	{
		data->m_visible = visible;
	}
}

void RenderServer::Instance3DSetRenderPass(RID instance, RenderRequestPass pass)
{
	if (Instance3D* data = m_storage.m_instanceOwner.GetOrNull(instance))
	{
		data->m_renderPass = pass;
	}
}

void RenderServer::Instance3DSetRenderPriority(RID instance, int priority)
{
	if (Instance3D* data = m_storage.m_instanceOwner.GetOrNull(instance))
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
	ScenarioData* scenarioData = m_storage.m_scenarioOwner.GetOrNull(scenarioRID);

	if (scenarioData == nullptr)
	{
		return;
	}

	// 2) Every instance of the Scenario contributes a request or a light.
	for (RID instanceRID : scenarioData->m_instances)
	{
		Instance3D* instance = m_storage.m_instanceOwner.GetOrNull(instanceRID);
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
			LightData* lightData = m_storage.m_lightOwner.GetOrNull(instance->m_base);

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
		MeshData* meshData = m_storage.m_meshOwner.GetOrNull(instance->m_base);
		if (meshData == nullptr)
		{
			return request;
		}

		VertexBufferData* vertexBufferData = m_storage.m_vertexBufferOwner.GetOrNull(meshData->m_vertexBufferRID);
		if (vertexBufferData == nullptr)
		{
			return request;
		}

		request.m_vertexBuffer = vertexBufferData->m_vertexBuffer;

		if (meshData->m_indexBufferRID != RID::Invalid)
		{
			IndexBufferData* indexBufferData = m_storage.m_indexBufferOwner.GetOrNull(meshData->m_indexBufferRID);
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
	m_storage.m_materialSources.erase(material);
	m_storage.m_materialOwner.Free(material);
}

MaterialData* RenderServer::GetMaterialData(RID material)
{
	auto found = m_storage.m_materialSources.find(material);
	if (found != m_storage.m_materialSources.end())
	{
		auto* resource = ObjectDatabase::GetInstance<MaterialResource>(found->second);
		if (resource == nullptr)
		{
			return nullptr;
		}
		PrepareMaterial(*resource);
	}
	return m_storage.m_materialOwner.GetOrNull(material);
}

RID RenderServer::MaterialCreateTransient(MaterialData const& data)
{
	MaterialData material = data;
	RID const defaults[] = {m_storage.m_defaultWhiteTexture, m_storage.m_defaultNormalTexture, m_storage.m_defaultSGETexture};
	for (unsigned int slot = 0; slot < SurfaceTextureSlot::Count; ++slot)
	{
		auto found = std::find_if(material.m_textures.begin(), material.m_textures.end(),
			[&](MaterialTextureBinding const& binding) { return binding.m_slot == slot; });
		if (found == material.m_textures.end())
		{
			material.m_textures.push_back({slot, defaults[slot], SamplerMode::POINT_CLAMP});
		}
	}
	for (auto& binding : material.m_textures)
	{
		if (!binding.m_texture.IsValid())
		{
			binding.m_texture = binding.m_slot < SurfaceTextureSlot::Count ? defaults[binding.m_slot] : defaults[0];
			binding.m_samplerMode = SamplerMode::POINT_CLAMP;
		}
	}
	RID rid = m_storage.m_materialOwner.CreateRID(material);
	m_storage.m_transientMaterials.push_back(rid);
	return rid;
}

RID RenderServer::PrepareMaterial(MaterialResource& resource)
{
	resource.PrepareShader();
	resource.UpdateShaderCache();
	if (!m_storage.m_materialOwner.Exist(resource.m_materialRID))
	{
		resource.m_materialRID                              = m_storage.m_materialOwner.CreateRID();
		resource.m_renderDirty                              = true;
		m_storage.m_materialSources[resource.m_materialRID] = resource.GetObjectID();
	}
	auto& material = *m_storage.m_materialOwner.GetOrNull(resource.m_materialRID);
	RID   shader   = resource.m_shaderResource.IsValid() && !resource.m_shaderResource->IsEmpty()
						 ? resource.m_shaderResource->GetShaderRID()
						 : GetDefaultUnlitShaderResource()->GetShaderRID();
	if (!resource.m_renderDirty && material.m_shader == shader)
	{
		return resource.m_materialRID;
	}
	material               = {};
	material.m_shader      = shader;
	resource.m_renderDirty = false;
	RID const defaults[] = {m_storage.m_defaultWhiteTexture, m_storage.m_defaultNormalTexture, m_storage.m_defaultSGETexture};
	unsigned int const surfaceCount = dynamic_cast<StandardMaterial2D*>(&resource) != nullptr ? 1 : SurfaceTextureSlot::Count;
	for (unsigned int slot = 0; slot < surfaceCount; ++slot)
	{
		material.m_textures.push_back({slot, defaults[slot], SamplerMode::POINT_CLAMP});
	}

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
				case Variant::Type::Int:
					data = &value.As<int>();
					break;
				case Variant::Type::Float:
					data = &value.As<float>();
					break;
				case Variant::Type::Vector2:
					data = &value.As<Vector2>();
					break;
				case Variant::Type::Vector3:
					data = &value.As<Vector3>();
					break;
				case Variant::Type::Vector4:
					data = &value.As<Vector4>();
					break;
				case Variant::Type::Color:
					data = &value.As<Color>();
					break;
				default:
					break;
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
				unsigned int const slot = uniform.m_textureSlot;
				MaterialTextureBinding binding{
					slot, texture != nullptr ? texture->GetTextureRID()
						: (slot < SurfaceTextureSlot::Count ? defaults[slot] : defaults[SurfaceTextureSlot::Diffuse]),
					texture != nullptr ? resource.m_samplerMode : SamplerMode::POINT_CLAMP};
				if (slot < surfaceCount)
				{
					material.m_textures[slot] = binding;
				}
				else
				{
					material.m_textures.push_back(binding);
				}
				break;
			}
			}
		}
	}
	return resource.m_materialRID;
}

RID RenderServer::RegisterVertexBuffer(VertexBuffer* vertexBuffer)
{
	RID               vertexBufferRID = m_storage.m_vertexBufferOwner.CreateRID();
	VertexBufferData* data            = m_storage.m_vertexBufferOwner.GetOrNull(vertexBufferRID);
	data->m_vertexBuffer              = vertexBuffer;

	return vertexBufferRID;
}

void RenderServer::FreeVertexBuffer(RID vertexBuffer)
{
	VertexBufferData* data = m_storage.m_vertexBufferOwner.GetOrNull(vertexBuffer);
	if (data == nullptr)
	{
		return;
	}

	delete data->m_vertexBuffer;
	data->m_vertexBuffer = nullptr;

	m_storage.m_vertexBufferOwner.Free(vertexBuffer);
}

RID RenderServer::RegisterIndexBuffer(IndexBuffer* indexBuffer)
{
	RID              indexBufferRID = m_storage.m_indexBufferOwner.CreateRID();
	IndexBufferData* data           = m_storage.m_indexBufferOwner.GetOrNull(indexBufferRID);
	data->m_indexBuffer             = indexBuffer;

	return indexBufferRID;
}

void RenderServer::FreeIndexBuffer(RID indexBuffer)
{
	IndexBufferData* data = m_storage.m_indexBufferOwner.GetOrNull(indexBuffer);
	if (data == nullptr)
	{
		return;
	}

	delete data->m_indexBuffer;
	data->m_indexBuffer = nullptr;

	m_storage.m_indexBufferOwner.Free(indexBuffer);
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

	RID       meshRID = m_storage.m_meshOwner.CreateRID();
	MeshData* data    = m_storage.m_meshOwner.GetOrNull(meshRID);

	if (!PrepareMeshData(*data, meshResource))
	{
		m_storage.m_meshOwner.Free(meshRID);
		return RID::Invalid;
	}

	return meshRID;
}

void RenderServer::MeshRefresh(RID mesh, MeshResource const& meshResource)
{
	MeshData* data = m_storage.m_meshOwner.GetOrNull(mesh);
	if (data != nullptr)
	{
		PrepareMeshData(*data, meshResource);
	}
}

void RenderServer::MeshFree(RID mesh)
{
	MeshData* data = m_storage.m_meshOwner.GetOrNull(mesh);
	if (data == nullptr)
	{
		return;
	}

	// 1) Every instance that points at this Mesh RID loses its Base.
	// 2) The switch keeps other Base types untouched when they are added later.
	for (RID rid : m_storage.m_instanceOwner.GetRIDList())
	{
		Instance3D* instance = m_storage.m_instanceOwner.GetOrNull(rid);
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

	m_storage.m_meshOwner.Free(mesh);
}

RID RenderServer::TextureCreate(TextureResource const& resource)
{
	if (!m_started || resource.IsEmpty())
	{
		return RID::Invalid;
	}
	return CreateGPUTexture(
		resource.GetName().ToUtf8().c_str(),
		resource.GetDimensions(),
		resource.GetChannels(),
		resource.GetImage()->GetRawData());
}

bool RenderServer::TextureRefresh(RID texture, TextureResource const& resource)
{
	auto* target = m_storage.m_textureOwner.GetOrNull(texture);
	if (target == nullptr)
	{
		return false;
	}
	RID   replacement = TextureCreate(resource);
	auto* source      = m_storage.m_textureOwner.GetOrNull(replacement);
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
	m_storage.m_textureOwner.Free(texture);
}

RID RenderServer::ScenarioCreate()
{
	return m_storage.m_scenarioOwner.CreateRID();
}

void RenderServer::ScenarioFree(RID scenario)
{
	if (m_storage.m_scenarioOwner.GetOrNull(scenario) == nullptr)
	{
		return;
	}

	for (RID rid : m_storage.m_instanceOwner.GetRIDList())
	{
		Instance3D* instance = m_storage.m_instanceOwner.GetOrNull(rid);
		if (instance->m_scenario == scenario)
		{
			instance->m_scenario = RID::Invalid;
		}
	}

	for (RID rid : m_storage.m_viewportOwner.GetRIDList())
	{
		ViewportData* viewport = m_storage.m_viewportOwner.GetOrNull(rid);
		if (viewport->m_render3D.m_scenario == scenario)
		{
			viewport->m_render3D.m_scenario = RID::Invalid;
		}
	}

	m_storage.m_scenarioOwner.Free(scenario);
}

void RenderServer::Instance3DSetBase(RID instance, RID base)
{
	Instance3D* data = m_storage.m_instanceOwner.GetOrNull(instance);
	if (data == nullptr)
	{
		return;
	}

	// A Base RID defines the instance type only while its owner still holds the RID.
	Instance3DBaseType baseType = Instance3DBaseType::None;
	if (base != RID::Invalid && m_storage.m_meshOwner.GetOrNull(base) != nullptr)
	{
		baseType = Instance3DBaseType::Mesh;
	}
	else if (base != RID::Invalid && m_storage.m_lightOwner.GetOrNull(base) != nullptr)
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
	Instance3D* data = m_storage.m_instanceOwner.GetOrNull(instance);
	if (data == nullptr)
	{
		return;
	}

	if (scenario != RID::Invalid && m_storage.m_scenarioOwner.GetOrNull(scenario) == nullptr)
	{
		return;
	}

	// 1) Leave the previous Scenario list.
	// 2) Join the new one so Render() visits this instance again.
	ScenarioData* oldScenarioData = m_storage.m_scenarioOwner.GetOrNull(data->m_scenario);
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

	ScenarioData* newScenarioData = m_storage.m_scenarioOwner.GetOrNull(scenario);
	if (newScenarioData != nullptr)
	{
		newScenarioData->m_instances.push_back(instance);
	}
}

void RenderServer::ViewportSetScenario(RID viewport, RID scenario)
{
	ViewportData* data = m_storage.m_viewportOwner.GetOrNull(viewport);
	if (data == nullptr)
	{
		return;
	}

	if (scenario != RID::Invalid && m_storage.m_scenarioOwner.GetOrNull(scenario) == nullptr)
	{
		return;
	}

	data->m_render3D.m_scenario = scenario;
}

void RenderServer::ViewportSetPresentToScreen(RID viewport, bool presentToScreen)
{
	ViewportData* data = m_storage.m_viewportOwner.GetOrNull(viewport);
	if (data != nullptr)
	{
		data->m_presentToScreen = presentToScreen;
	}
}

void RenderServer::CanvasItemSetChildrenClip(RID item, bool enabled, Vector2 const& size)
{
	if (CanvasItemData* data = m_storage.m_canvasItemOwner.GetOrNull(item))
	{
		data->m_clipChildren     = enabled;
		data->m_childrenClipSize = size;
	}
}

void RenderServer::CanvasItemAddViewportRect(RID item, RID viewport, Rect2 const& rect)
{
	if (CanvasItemData* data = m_storage.m_canvasItemOwner.GetOrNull(item))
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
	if (MeshData* data = m_storage.m_meshOwner.GetOrNull(mesh))
	{
		data->m_materialResource = material;
	}
}

void RenderServer::Instance3DSetMaterialOverride(RID instance, Ref<MaterialResource> const& material)
{
	ERR_FAIL_COND_MSG(
		material.IsValid() && dynamic_cast<StandardMaterial2D*>(material.Get()) != nullptr,
		"3D geometry cannot use a StandardMaterial2D.");
	if (Instance3D* data = m_storage.m_instanceOwner.GetOrNull(instance))
	{
		data->m_materialOverride = material;
	}
}

ShaderData* ResolveShader(RID shader)
{
	return g_engine != nullptr && g_engine->m_renderServer != nullptr ? g_engine->m_renderServer->GetShaderData(shader)
																	  : nullptr;
}

TextureData* ResolveTexture(RID texture)
{
	return g_engine != nullptr && g_engine->m_renderServer != nullptr
			   ? g_engine->m_renderServer->GetTextureData(texture)
			   : nullptr;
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
	viewport->m_outputRect       = AABB2(Vector2::Zero, (Vector2)dimensions);
	auto refresh                 = [&](RID& target, char const* name, bool depth = false)
	{
		RID replacement =
			depth ? CreateDepthStencilTexture(name, dimensions) : CreateRenderTargetTexture(name, dimensions);
		if (!replacement.IsValid())
		{
			return;
		}
		auto* old = ResolveTexture(target);
		if (old != nullptr)
		{
			old->Swap(*ResolveTexture(replacement));
			TextureFree(replacement);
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
	if (!viewport->m_render3D.m_mainLightShadowMap.IsValid())
	{
		viewport->m_render3D.m_mainLightShadowMap = CreateDepthStencilTexture("MainLightShadowMap", IntVec2(1024, 1024));
	}
	// refresh(viewport->m_render3D.m_pingTexture, "Ping");
	// refresh(viewport->m_render3D.m_pongTexture, "Pong");
}

void RenderServer::DestroyViewportResources(ViewportData* viewport)
{
	if (viewport == nullptr)
	{
		return;
	}



	// Keep destruction centralized so every raw pointer is cleared immediately.
	RID* textures[] = {
		&viewport->m_viewportOutputTexture,        &viewport->m_render3D.m_sceneColorTexture,
		&viewport->m_render3D.m_sceneDepthTexture, &viewport->m_render3D.m_sceneNormalTexture,
		&viewport->m_render3D.m_pingTexture,       &viewport->m_render3D.m_pongTexture,
		&viewport->m_render3D.m_mainLightShadowMap,
	};

	for (RID* texture : textures)
	{
		if (texture->IsValid())
		{
			TextureFree(*texture);
			*texture = RID::Invalid;
		}
	}
}

RID RenderServer::CreateRenderTargetTexture(char const* name, IntVec2 dimensions)
{
	if (!m_started || dimensions.x <= 0 || dimensions.y <= 0)
	{
		return RID::Invalid;
	}

	return TextureRegister(m_renderBackend->CreateRenderTargetTexture(name, dimensions));
}

RID RenderServer::CreateDepthStencilTexture(char const* name, IntVec2 dimensions)
{
	return TextureRegister(m_renderBackend->CreateDepthStencilTexture(name, dimensions));
}

void RenderServer::RenderViewport(ViewportData* viewport)
{
	if (viewport == nullptr || !viewport->m_viewportOutputTexture.IsValid() || viewport->m_outputResolution.x <= 0
		|| viewport->m_outputResolution.y <= 0)
	{
		return;
	}

	// 1) Prepare requests and resources for this viewport.
	CameraData const* camera = m_storage.m_cameraOwner.GetOrNull(viewport->m_render3D.m_camera);
	float             aspect = static_cast<float>(viewport->m_outputResolution.x) / viewport->m_outputResolution.y;
	for (auto& requests : viewport->m_renderRequests)
	{
		std::stable_sort(
			requests.begin(),
			requests.end(),
			[](RenderRequest const& a, RenderRequest const& b)
			{
				return a.m_renderPriority < b.m_renderPriority;
			});
	}

	RenderFrameData frame3D;
	frame3D.m_copyShader    = m_storage.m_copyShader;
	frame3D.m_shadowCastShader = m_storage.m_shadowCastShader;
	frame3D.m_mainLightShadowMap = viewport->m_render3D.m_mainLightShadowMap;
	ShadowConstants shadows;
	if (viewport->m_render3D.m_directionalLight.m_instance != nullptr)
	{
		frame3D.m_hasMainLight = true;
		CameraData lightCamera;
		lightCamera.m_mode = CameraMode::Orthographic;
		lightCamera.m_cameraToWorld = viewport->m_render3D.m_directionalLight.m_instance->m_transform;
		lightCamera.m_nearZ = 0.1f;
		lightCamera.m_farZ = 100.f;
		lightCamera.m_size = 20.f;
		frame3D.m_mainLightProjection = Projection(lightCamera, 1.f);
		shadows.m_worldToLightClip = frame3D.m_mainLightProjection.GetRenderToClipTransform();
		shadows.m_worldToLightClip.Append(frame3D.m_mainLightProjection.GetCameraToRenderTransform());
		shadows.m_worldToLightClip.Append(frame3D.m_mainLightProjection.GetWorldToCameraTransform());
		shadows.m_enabled = frame3D.m_mainLightShadowMap.IsValid() && frame3D.m_shadowCastShader.IsValid();
	}
	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Shadow, shadows);
	frame3D.m_defaultWhite  = m_storage.m_defaultWhiteTexture;
	frame3D.m_defaultNormal = m_storage.m_defaultNormalTexture;
	frame3D.m_sceneColor    = viewport->m_render3D.m_sceneColorTexture;
	frame3D.m_sceneDepth    = viewport->m_render3D.m_sceneDepthTexture;
	frame3D.m_sceneNormal   = viewport->m_render3D.m_sceneNormalTexture;
	frame3D.m_output        = viewport->m_viewportOutputTexture;
	RenderFrameData frame2D;
	frame2D.m_output = viewport->m_viewportOutputTexture;

	// 2) Record the independent pipelines into one graph, followed by presentation.
	m_graph.Reset();
	auto& clearOutput = m_graph.AddFullscreenPass("ClearOutput");
	clearOutput.SetColorAttachment(0, frame2D.m_output, viewport->m_clearColor);
	auto& clearScene = m_graph.AddFullscreenPass("ClearScene");
	clearScene.SetColorAttachment(0, frame3D.m_sceneColor, viewport->m_clearColor);
	clearScene.SetColorAttachment(1, frame3D.m_sceneNormal, Color(128.f / 255.f, 128.f / 255.f, 128.f / 255.f, 1.f));
	clearScene.SetDepthAttachment(frame3D.m_sceneDepth, true);
	if (camera != nullptr)
	{
		ViewportData::RenderRequestArray requests3D;
		auto&                            opaque = requests3D[static_cast<size_t>(RenderRequestPass::Opaque)];
		opaque = viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::Opaque)];
		requests3D[static_cast<size_t>(RenderRequestPass::Transparent)] =
			viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::Transparent)];
		frame3D.m_renderRequests = &requests3D;
		LightConstants lights    = PrepareLightConstants(viewport);
		m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Light, lights);
		Projection projection(*camera, aspect);
		m_renderPipeline3D->Record(&m_graph, &frame3D, projection);
	}

	ViewportData::RenderRequestArray requests2D;
	auto&                            ui = requests2D[static_cast<size_t>(RenderRequestPass::UI)];
	auto const& canvasRequests          = viewport->m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)];
	ui.insert(ui.end(), canvasRequests.begin(), canvasRequests.end());
	frame2D.m_renderRequests = &requests2D;
	CameraData uiCamera;
	uiCamera.m_mode  = CameraMode::Orthographic;
	uiCamera.m_size  = static_cast<float>(viewport->m_outputResolution.y);
	uiCamera.m_nearZ = 0.f;
	uiCamera.m_farZ  = 1.f;
	Projection uiProjection(uiCamera, aspect, true);
	m_renderPipeline2D->Record(&m_graph, &frame2D, uiProjection);

	if (viewport->m_presentToScreen && g_engine != nullptr && g_engine->m_windowSystem != nullptr)
	{
		IntVec2 resolution = g_engine->m_windowSystem->GetClientDimensions();
		if (resolution.x > 0 && resolution.y > 0)
		{
			auto& present = m_graph.AddFullscreenPass("FinalCopyToBackBuffer");
			present.SetBackBufferAttachment(resolution);
			present.DrawFullscreen(
				m_storage.m_copyShader,
				{
					{ PostProcessTextureSlot::Color, frame2D.m_output },
					{ PostProcessTextureSlot::Depth, m_storage.m_defaultWhiteTexture },
					{ PostProcessTextureSlot::Normal, m_storage.m_defaultNormalTexture },
				});
		}
	}

	// 3) Execute synchronously before releasing the recorded data.
	ExecuteRenderGraph(&m_graph);
	m_graph.Reset();
}

void RenderServer::CreateDefaultResources()
{
	if (m_storage.m_defaultUnlit.IsValid())
	{
		return;
	}

	m_storage.m_defaultWhiteTexture   = CreateGPUTexture("DefaultWhite", IntVec2(2, 2), 4, kDefaultWhiteTexture);
	m_storage.m_defaultMagentaTexture = CreateGPUTexture("DefaultMagenta", IntVec2(2, 2), 4, kDefaultMagentaTexture);
	m_storage.m_defaultNormalTexture  = CreateGPUTexture("DefaultNormal", IntVec2(2, 2), 4, kDefaultNormalTexture);
	m_storage.m_defaultSGETexture     = CreateGPUTexture("DefaultSGE", IntVec2(2, 2), 4, kDefaultSGETexture);
	m_storage.m_copyShader =
		GetBuiltinShaderResource("PostProcessCopy", BuiltinShaders::PostProcessCopy)->GetShaderRID();

	auto shadowCast = GetBuiltinShaderResource("ShadowCast", BuiltinShaders::ShadowCast);
	m_storage.m_shadowCastShader = shadowCast.IsValid() ? shadowCast->GetShaderRID() : RID::Invalid;

	m_storage.m_defaultUnlit      = GetBuiltinShaderResource("DefaultUnlit", BuiltinShaders::DefaultUnlit);
	m_storage.m_defaultUI         = GetBuiltinShaderResource("DefaultUI", BuiltinShaders::DefaultUI);
	m_storage.m_defaultLit        = GetBuiltinShaderResource("DefaultLit", BuiltinShaders::DefaultLit);
	m_storage.m_defaultMaterial   = CreateRef<StandardMaterial3D>();
	m_storage.m_defaultMaterial2D = CreateRef<StandardMaterial2D>();

	m_storage.m_defaultMaterial->PrepareShader();
	m_storage.m_defaultMaterial2D->PrepareShader();
}

void RenderServer::ReleaseDefaultResources()
{
	if (!m_storage.m_defaultUnlit.IsValid())
	{
		return;
	}

	m_storage.m_defaultMaterial   = nullptr;
	m_storage.m_defaultMaterial2D = nullptr;
	m_storage.m_defaultLit        = nullptr;
	m_storage.m_defaultUnlit      = nullptr;
	m_storage.m_defaultUI         = nullptr;
	m_storage.m_builtinShaderResources.clear();
	TextureFree(m_storage.m_defaultWhiteTexture);
	TextureFree(m_storage.m_defaultMagentaTexture);
	TextureFree(m_storage.m_defaultNormalTexture);
	TextureFree(m_storage.m_defaultSGETexture);
	m_storage.m_copyShader            = RID::Invalid;
	m_storage.m_shadowCastShader      = RID::Invalid;
	m_storage.m_defaultWhiteTexture   = RID::Invalid;
	m_storage.m_defaultMagentaTexture = RID::Invalid;
	m_storage.m_defaultNormalTexture  = RID::Invalid;
	m_storage.m_defaultSGETexture     = RID::Invalid;
}

Ref<ShaderResource> RenderServer::GetBuiltinShaderResource(
	std::string const& name, std::string_view source, ShaderConfig config)
{
	if (name == "DefaultUI")
	{
		config.m_blendMode      = BlendMode::ALPHA;
		config.m_depthMode      = DepthMode::READ_ONLY_ALWAYS;
		config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
	}
	else if (name == "PostProcessCopy")
	{
		config.m_depthMode      = DepthMode::DISABLED;
		config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
	}
	std::string key   = name + ":" + std::to_string(static_cast<int>(config.m_blendMode)) + ":"
						+ std::to_string(static_cast<int>(config.m_depthMode)) + ":"
						+ std::to_string(static_cast<int>(config.m_rasterizerMode));
	auto        found = m_storage.m_builtinShaderResources.find(key);
	if (found != m_storage.m_builtinShaderResources.end())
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
	m_storage.m_builtinShaderResources.emplace(key, resource);
	return resource;
}

Ref<ShaderResource> RenderServer::GetDefaultUnlitShaderResource() const
{
	return m_storage.m_defaultUnlit;
}

Ref<MaterialResource> RenderServer::GetDefaultMaterialResource() const
{
	return m_storage.m_defaultMaterial;
}

LightConstants RenderServer::PrepareLightConstants(ViewportData const* viewport)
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

	return lightConstants;
}

bool RenderServer::ExecuteRenderRequest(RenderRequest const* request, RenderGraph::RasterPass const* pass, RID shaderOverride)
{
	if (request == nullptr)
	{
		return false;
	}

	if (request->m_vertexBuffer == nullptr)
	{
		return true;
	}

	ShaderData* shader = nullptr;
	Color tint = Color::White;
	if (shaderOverride.IsValid())
	{
		shader = GetShaderData(shaderOverride);
		if (shader == nullptr)
		{
			return false;
		}
		m_renderBackend->BindShader(shader);
	}
	else
	{
		MaterialData* material = GetMaterialData(request->m_material);
		if (material == nullptr || GetShaderData(material->m_shader) == nullptr)
		{
			return false;
		}
		auto validBinding = [&](MaterialTextureBinding const* binding)
		{
			if (!binding->m_texture.IsValid())
			{
				return binding->m_slot < PostProcessTextureSlot::MaxSamplerSlots
					   && binding->m_samplerMode >= SamplerMode::POINT_CLAMP && binding->m_samplerMode < SamplerMode::COUNT;
			}

			TextureData* texture = GetTextureData(binding->m_texture);
			return binding->m_slot < PostProcessTextureSlot::MaxSamplerSlots
				   && binding->m_samplerMode >= SamplerMode::POINT_CLAMP && binding->m_samplerMode < SamplerMode::COUNT
				   && texture != nullptr && texture->m_shaderResourceView != nullptr
				   && !pass->UsesAttachment(binding->m_texture);
		};
		for (auto const& binding : material->m_textures)
		{
			if (!validBinding(&binding))
			{
				return false;
			}
		}
		if (request->m_canvas.has_value())
		{
			MaterialTextureBinding binding{
				SurfaceTextureSlot::Diffuse, request->m_canvas->m_diffuseTexture, request->m_canvas->m_samplerMode };
			if (!validBinding(&binding))
			{
				return false;
			}
		}
		if (!m_renderBackend->BindMaterial(material))
		{
			return false;
		}
		if (request->m_canvas.has_value())
		{
			auto const& canvas = *request->m_canvas;
			TextureData* texture = GetTextureData(
				canvas.m_diffuseTexture.IsValid() ? canvas.m_diffuseTexture : m_storage.m_defaultWhiteTexture);
			m_renderBackend->BindTexture(texture, SurfaceTextureSlot::Diffuse);
			m_renderBackend->BindSampler(canvas.m_samplerMode, SurfaceTextureSlot::Diffuse);
		}

		shader = GetShaderData(material->m_shader);
		tint = material->m_tint;
	}

	if (pass->m_depthReadOnly && shader->m_config.m_depthMode == DepthMode::READ_WRITE_LESS_EQUAL)
	{
		m_renderBackend->SetDepthMode(DepthMode::READ_ONLY_LESS_EQUAL);
	}

	ModelConstants modelData;
	modelData.m_modelToWorld  = request->m_modelToWorld;
	modelData.m_modelColor[0] = tint.r;
	modelData.m_modelColor[1] = tint.g;
	modelData.m_modelColor[2] = tint.b;
	modelData.m_modelColor[3] = tint.a;
	m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::Model, modelData);
	if (request->m_indexBuffer != nullptr)
	{
		m_renderBackend->DrawIndexedVertexBuffer(request->m_vertexBuffer, request->m_indexBuffer);
	}
	else
	{
		m_renderBackend->DrawVertexBuffer(request->m_vertexBuffer);
	}
	return true;
}

bool RenderServer::ExecuteRenderGraph(RenderGraph const* graph)
{
	if (graph == nullptr || m_renderBackend == nullptr || !m_started)
	{
		ERR_PRINT("RenderServer cannot execute a null graph or render before startup.\n");
		return false;
	}

	bool success       = true;
	auto resetBindings = [&]()
	{
		m_renderBackend->UnbindAllShaderResourceViews();
		m_renderBackend->BindConstantBuffer(nullptr, 6);
		for (unsigned int slot = 0; slot < PostProcessTextureSlot::MaxSamplerSlots; ++slot)
		{
			m_renderBackend->BindSampler(SamplerMode::POINT_CLAMP, slot);
		}
	};
	for (auto const& pass : graph->m_passes)
	{
		auto fail = [&](char const* operation)
		{
			ERR_PRINT(Stringf("RenderServer pass '%s': %s.\n", pass.m_name.c_str(), operation));
			success = false;
		};

		// 1) Resolve and validate all attachments before changing output state.
		resetBindings();
		std::array<TextureData*, 2> colors     = {};
		TextureData*                depth      = nullptr;
		IntVec2                     targetSize = pass.m_backBuffer ? pass.m_backBufferResolution : IntVec2::Zero;
		bool                        valid = !pass.m_invalidAttachments && !(pass.m_clearDepth && pass.m_depthReadOnly);
		bool                        hasTarget = pass.m_backBuffer;
		for (size_t slot = 0; slot < colors.size(); ++slot)
		{
			auto const& attachment = pass.m_colors[slot];
			if (!attachment.m_texture.IsValid())
			{
				valid = valid && !attachment.m_clearColor.has_value();
				continue;
			}
			colors[slot] = GetTextureData(attachment.m_texture);
			if (colors[slot] == nullptr || colors[slot]->m_renderTargetView == nullptr || pass.m_backBuffer)
			{
				valid = false;
				continue;
			}
			IntVec2 size = colors[slot]->m_dimensions;
			if (hasTarget && size != targetSize)
			{
				valid = false;
			}
			targetSize = size;
			hasTarget  = true;
		}
		if (pass.m_colors[0].m_texture.IsValid() && pass.m_colors[0].m_texture == pass.m_colors[1].m_texture)
		{
			valid = false;
		}
		if (pass.m_depth.IsValid())
		{
			depth = GetTextureData(pass.m_depth);
			if (depth == nullptr || depth->m_depthStencilView == nullptr || pass.m_backBuffer)
			{
				valid = false;
			}
			else
			{
				if ((hasTarget && depth->m_dimensions != targetSize) || pass.m_depth == pass.m_colors[0].m_texture
					|| pass.m_depth == pass.m_colors[1].m_texture)
				{
					valid = false;
				}
				targetSize = depth->m_dimensions;
				hasTarget  = true;
			}
		}
		else if (pass.m_clearDepth || pass.m_depthReadOnly)
		{
			valid = false;
		}
		for (auto const& input : pass.m_inputs)
		{
			TextureData* texture = GetTextureData(input.m_texture);
			if (input.m_slot < PostProcessTextureSlot::MaxSamplerSlots || input.m_slot >= RenderPassTextureSlot::Count
				|| texture == nullptr || texture->m_shaderResourceView == nullptr || pass.UsesAttachment(input.m_texture))
			{
				valid = false;
			}
		}
		IntVec2 resolution = pass.m_customViewport ? pass.m_resolution : targetSize;
		IntVec2 topLeft    = pass.m_customViewport ? pass.m_topLeft : IntVec2::Zero;
		if (!valid || !hasTarget || targetSize.x <= 0 || targetSize.y <= 0)
		{
			fail("invalid, conflicting or mismatched render attachments");
			continue;
		}
		if (resolution.x <= 0 || resolution.y <= 0 || topLeft.x < 0 || topLeft.y < 0
			|| static_cast<int64_t>(topLeft.x) + resolution.x > targetSize.x
			|| static_cast<int64_t>(topLeft.y) + resolution.y > targetSize.y)
		{
			fail("invalid viewport bounds");
			continue;
		}

		// 2) Apply attachments, load operations, viewport and projection.
		m_renderBackend->BeginEvent(pass.m_name);
		if (pass.m_backBuffer)
		{
			m_renderBackend->BindBackBuffer();
		}
		else
		{
			m_renderBackend->BindRenderTargets(colors[0], depth, colors[1]);
		}
		for (size_t slot = 0; slot < colors.size(); ++slot)
		{
			if (pass.m_colors[slot].m_clearColor)
			{
				m_renderBackend->ClearRenderTarget(colors[slot], *pass.m_colors[slot].m_clearColor);
			}
		}
		if (pass.m_clearDepth)
		{
			m_renderBackend->ClearDepthStencil(depth);
		}
		m_renderBackend->SetViewport(resolution, topLeft);
		m_renderBackend->BindCamera(pass.m_projection);
		PostProcessConstants viewConstants;
		viewConstants.m_screenDimensions = Vector2(static_cast<float>(resolution.x), static_cast<float>(resolution.y));
		viewConstants.m_cameraNear = pass.m_projection.GetNearZ();
		viewConstants.m_cameraFar = pass.m_projection.GetFarZ();
		m_renderBackend->UpdateAndBindConstantBuffer(BuiltinConstantBufferType::PostProcess, viewConstants);
		for (auto const& input : pass.m_inputs)
		{
			m_renderBackend->BindTexture(GetTextureData(input.m_texture), input.m_slot);
		}

		// 3) Execute independent draws, keeping failures local.
		for (auto const& draw : pass.m_draws)
		{
			switch (draw.m_type)
			{
			case RenderGraph::DrawCommandType::Requests:
			{
				for (auto const& request : draw.m_requests)
				{
					if (!ExecuteRenderRequest(&request, &pass, draw.m_shader))
					{
						fail("invalid render request");
					}
				}
				break;
			}
			case RenderGraph::DrawCommandType::Fullscreen:
			{
				m_renderBackend->UnbindMaterialTextures();
				m_renderBackend->BindConstantBuffer(nullptr, 6);
				ShaderData* shader      = GetShaderData(draw.m_shader);
				bool        inputsValid = shader != nullptr;
				std::array<bool, PostProcessTextureSlot::MaxSamplerSlots> usedSlots = {};
				for (auto const& input : draw.m_inputs)
				{
					TextureData* texture = GetTextureData(input.m_texture);
					if (input.m_slot >= usedSlots.size() || input.m_samplerMode < SamplerMode::POINT_CLAMP
						|| input.m_samplerMode >= SamplerMode::COUNT || texture == nullptr
						|| texture->m_shaderResourceView == nullptr || pass.UsesAttachment(input.m_texture))
					{
						inputsValid = false;
						continue;
					}
					if (usedSlots[input.m_slot])
					{
						inputsValid = false;
					}
					usedSlots[input.m_slot] = true;
				}
				if (!inputsValid)
				{
					fail("invalid fullscreen shader, input or attachment access");
					break;
				}
				for (auto const& input : draw.m_inputs)
				{
					m_renderBackend->BindTexture(GetTextureData(input.m_texture), input.m_slot);
					m_renderBackend->BindSampler(input.m_samplerMode, input.m_slot);
				}
				m_renderBackend->DrawFullscreenTriangle(shader, nullptr, pass.m_depthReadOnly);
				break;
			}
			}
		}
		m_renderBackend->EndEvent();
	}
	resetBindings();
	return success;
}
