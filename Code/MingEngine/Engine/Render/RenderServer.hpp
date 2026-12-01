#pragma once

#include "MingEngine/Core/Object/Object.hpp"

#include "MingEngine/Core/Render/RID.hpp"
#include "MingEngine/Engine/Render/RenderContext.hpp"
#include "MingEngine/Scene/Resource/MaterialResource.hpp"
#include "MingEngine/Scene/Resource/MeshResource.hpp"
#include "MingEngine/Scene/Resource/ShaderResource.hpp"

#include <map>
#include <unordered_map>
#include <string>
#include <string_view>

class Render2D;
class Render3D;
class RenderBackend;
class ConstantBuffer;

class RenderServer : public Object
{
	MCLASS(RenderServer, Object)

	friend class Render2D;
	friend class Render3D;
	friend class SkyboxPass;
	friend class OpaquePass;

public:
	explicit RenderServer(RendererServerConfig config);
	~RenderServer();

	RenderServer(RenderServer const&)            = delete;
	RenderServer& operator=(RenderServer const&) = delete;

	void Startup();
	void Shutdown();
	void BeginFrame();
	void EndFrame();

	void Render();

	RID           PrepareMaterial(MaterialResource& material);
	MaterialData* GetMaterialData(RID material);
	RID           MaterialCreateTransient(MaterialData const& data);
	ShaderData*   GetShaderData(RID shader);
	TextureData*  GetTextureData(RID texture);
	RID           TextureRegister(TextureData* data);
	void          ShaderFree(RID shader);
	void          ShaderReplace(RID shader, RID replacement);
	void          MaterialFree(RID material);

#pragma region Canvas API

	RID  CanvasItemCreate();
	void CanvasItemFree(RID item);
	void CanvasItemSetViewport(RID item, RID viewport);
	void CanvasItemSetParent(RID item, RID parent);
	void CanvasItemSetPosition(RID item, Vector2 const& position);
	void CanvasItemSetVisible(RID item, bool visible);
	void CanvasItemSetMaterial(RID item, Ref<MaterialResource> const& material);
	void CanvasItemSetTextureFilter(RID item, TextureFilter filter);
	void CanvasItemSetTextureRepeat(RID item, TextureRepeat repeat);
	void CanvasItemSetClip(RID item, bool enabled, Vector2 const& size);
	void CanvasItemSetChildrenClip(RID item, bool enabled, Vector2 const& size);
	void CanvasItemAddViewportRect(RID item, RID viewport, Rect2 const& rect);
	void CanvasItemClear(RID item);

	void CanvasItemAddRect(RID item, AABB2 const& rect, Color const& color);
	void CanvasItemAddTriangles(RID item, std::vector<Vertex> const& vertices);
	void CanvasItemAddTextureRect(
		RID item, RID texture, Rect2 const& rect, bool isTiling = false, Color const& color = Color::White);
	void CanvasItemAddTextureRectRegion(
		RID item, RID texture, Rect2 const& rect, Rect2 const& sourceRect, Color const& color);

#pragma endregion

#pragma region CanvasLayer API

	RID  CanvasLayerCreate();
	void CanvasLayerFree(RID layer);
	void CanvasLayerSetViewport(RID layer, RID viewport);
	void CanvasLayerAddChild(RID layer, RID child);
	void CanvasLayerRemoveChild(RID layer, RID child);

#pragma endregion

#pragma region Instance3D API

	RID  Instance3DCreate();
	void Instance3DFree(RID instance);

	void Instance3DSetBase(RID instance, RID base);
	void Instance3DSetMaterialOverride(RID instance, Ref<MaterialResource> const& material);
	void Instance3DSetTransform(RID instance, Matrix4x4 const& transform);
	void Instance3DSetVisible(RID instance, bool visible);
	void Instance3DSetRenderPass(RID instance, RenderRequestPass pass);
	void Instance3DSetRenderPriority(RID instance, int priority);
	void Instance3DSetScenario(RID instance, RID scenario);

#pragma endregion

#pragma region Viewport API

	// Viewport lifecycle:
	// 1) A Viewport creates its RID and initial size before entering a SceneTree.
	// 2) Entering / leaving a SceneTree only toggles the active flag.
	// 3) The RID and its GPU resources are released on destruction.
	RID  ViewportCreate();
	void ViewportFree(RID viewport);
	void ViewportSetActive(RID viewport, bool active);
	void ViewportSetResolution(RID viewport, IntVec2 size);
	void ViewportSetClearColor(RID viewport, Color color);
	void ViewportBeginFrame(RID viewport);
	void ViewportSetPostProcessChain(RID viewport, PostProcessChain const& chain);

	// Camera binding:
	// 1) Camera3D binds itself on EnterTree and clears on ExitTree.
	// 2) A Viewport without a camera still renders UI, but world passes are skipped.
	void ViewportSetCamera(RID viewport, RID camera);
	void ViewportFreeCamera(RID viewport, RID camera);

	void ViewportSubmitRenderRequest(RID viewport, RenderRequest const& request);
	RID  ViewportGetTexture(RID viewport) const;
	void ViewportSetScenario(RID viewport, RID scenario);
	void ViewportSetPresentToScreen(RID viewport, bool presentToScreen);

#pragma endregion

#pragma region Mesh API

	// Mesh registration:
	// 1) MeshCreate() uploads the CPU data and owns the GPU buffers until MeshFree().
	// 2) MeshRefresh() rebuilds the GPU buffers of an existing RID, so instances keep rendering.
	// 3) One MeshResource registers once, no matter how many instances share it.
	RID  MeshCreate(MeshResource const& meshResource);
	void MeshFree(RID mesh);
	void MeshRefresh(RID mesh, MeshResource const& meshResource);
	void MeshSetMaterial(RID mesh, Ref<MaterialResource> const& material);

#pragma endregion

#pragma region Texture API

	// Texture registration:
	// 1) TextureCreate() uploads the CPU image and owns the TextureData until TextureFree().
	// 2) TextureRefresh() rebuilds the TextureData of an existing RID, so meshes keep sampling it.
	// 3) One TextureResource registers once, no matter how many meshes reference it.
	RID  TextureCreate(TextureResource const& textureResource);
	void TextureFree(RID texture);
	bool TextureRefresh(RID texture, TextureResource const& textureResource);
	RID  TextureCreateRenderTarget(char const* name, IntVec2 dimensions);

#pragma endregion

#pragma region Scenario API

	RID  ScenarioCreate();
	void ScenarioFree(RID scenario);

#pragma endregion

#pragma region Light API

	RID  LightCreate(LightType type);
	void LightFree(RID rid);
	void LightSetColor(RID rid, Color const& color);
	void LightSetIntensity(RID rid, float intensity);
	void LightSetRange(RID rid, float range);
	void LightSetAttenuation(RID rid, float attenuation);
	void LightSetSpotAngle(RID rid, float angle);
	void LightSetSpotAttenuation(RID rid, float attenuation);

#pragma endregion

#pragma region Camera API

	RID  CameraCreate();
	void CameraFree(RID camera);

	void CameraSetTransform(RID camera, Matrix4x4 const& cameraToWorld);
	void CameraSetPerspective(RID camera, float fovDegrees, float nearZ, float farZ);
	void CameraSetOrthographic(RID camera, float size, float nearZ, float farZ);

#pragma endregion

	RID CreateShader(
		std::string const& name,
		std::string const& source,
		std::string const& sourcePath = {},
		ShaderConfig       config     = {});

	Ref<ShaderResource> GetBuiltinShaderResource(
		std::string const& name, std::string_view source, ShaderConfig config = {});

	// Default resources every system can fall back to; created by Startup() and released before the Backend.
	// e.g. meshes without a material draw with the default material, requests without a shader use the default unlit
	Ref<ShaderResource>   GetDefaultUnlitShaderResource() const;
	Ref<ShaderResource>   GetDefaultLitShaderResource() const;
	Ref<MaterialResource> GetDefaultMaterialResource() const;

	RID CreateGPUTexture(char const* name, IntVec2 dimensions, int bytesPerTexel, uint8_t const* data);

	void DestroyTexture(RID texture);

	VertexBuffer* CreateVertexBuffer(unsigned int size, unsigned int stride);
	VertexBuffer* CreateVertexBuffer(void const* data, unsigned int size, unsigned int stride);

	IndexBuffer* CreateIndexBuffer(unsigned int size);
	IndexBuffer* CreateIndexBuffer(void const* data, unsigned int size, unsigned int stride);

	void UpdateVertexBuffer(VertexBuffer* buffer, void const* data, unsigned int size);

	void CopyCPUToGPU(void const* data, unsigned int size, VertexBuffer* buffer);

private:
	static void BindMethods();

	void OnWindowResized(int width, int height);
	void RenderViewport(ViewportData* viewport, CameraData* camera);
	void ResizeViewport(ViewportData* viewport, IntVec2 dimensions);
	void DestroyViewportResources(ViewportData* viewport);
	void ClearSceneTargets(ViewportData* viewport);
	void CopySceneColorToOutput(ViewportData const* viewport);
	void CopyTextureToBackBuffer(RID colorTexture);
	void PrepareLightConstants(ViewportData const* viewport);
	void ExecuteRenderRequest(RenderRequest const& request);
	RID CreateRenderTargetTexture(char const* name, IntVec2 dimensions);
	RID CreateDepthStencilTexture(char const* name, IntVec2 dimensions);

	void          PrepareViewportData(ViewportData* viewportData);
	RenderRequest BuildInstance3DRenderRequest(Instance3D const* instance);

	// GPU buffer registrations stay private because only MeshCreate()/MeshFree() use them.
	RID  RegisterVertexBuffer(VertexBuffer* vertexBuffer);
	void FreeVertexBuffer(RID vertexBuffer);
	RID  RegisterIndexBuffer(IndexBuffer* indexBuffer);
	void FreeIndexBuffer(RID indexBuffer);

	// Rebuild the GPU resources a registration owns from the CPU data of its resource.
	// e.g. MeshCreate() and MeshRefresh() both go through PrepareMeshData()
	bool PrepareMeshData(MeshData& data, MeshResource const& meshResource);

	void PrepareCanvasLayerRequests(RID layer, RID viewport, ViewportData* viewportData);
	void PrepareCanvasItemRequests(
		RID            item,
		RID            viewport,
		ViewportData*  viewportData,
		Vector2 const& parentPosition,
		AABB2 const*   parentClip   = nullptr,
		TextureFilter  parentFilter = TextureFilter::Inherit,
		TextureRepeat  parentRepeat = TextureRepeat::Inherit);

private:
	RenderBackend* m_renderBackend = nullptr;
	Render2D*      m_render2D      = nullptr;
	Render3D*      m_render3D      = nullptr;
	bool           m_started       = false;

	RID             m_copyShader                      = RID::Invalid;
	RID             m_defaultWhiteTexture             = RID::Invalid;
	RID             m_defaultMagentaTexture           = RID::Invalid;
	RID             m_defaultNormalTexture            = RID::Invalid;
	RID             m_defaultSGETexture               = RID::Invalid;

	Ref<ShaderResource>   m_defaultUnlit;
	Ref<ShaderResource>   m_defaultUI;
	Ref<ShaderResource>   m_defaultLit;
	Ref<MaterialResource> m_defaultMaterial;
	Ref<MaterialResource> m_defaultMaterial2D;

	RIDOwner<CanvasItemData>   m_canvasItemOwner;
	RIDOwner<CanvasLayerData>  m_canvasLayerOwner;
	RIDOwner<LightData>        m_lightOwner;
	RIDOwner<MeshData>         m_meshOwner;
	RIDOwner<VertexBufferData> m_vertexBufferOwner;
	RIDOwner<IndexBufferData>  m_indexBufferOwner;
	RIDOwner<TextureData>      m_textureOwner;
	RIDOwner<MaterialData>     m_materialOwner;
	RIDOwner<ShaderData>       m_shaderOwner;
	RIDOwner<ScenarioData>     m_scenarioOwner;
	RIDOwner<Instance3D>       m_instanceOwner;
	RIDOwner<ViewportData>     m_viewportOwner;
	RIDOwner<CameraData>       m_cameraOwner;

	std::map<RID, ObjectID>                              m_materialSources;
	std::vector<RID>                                     m_transientMaterials;
	std::unordered_map<std::string, Ref<ShaderResource>> m_builtinShaderResources;
};
