#pragma once

#include "MingEngine/Engine/Application/SystemBase.hpp"
#include "MingEngine/Engine/Render/RenderBackend.hpp"
#include "MingEngine/Scene/Resource/ShaderResource.hpp"

#include <string>
#include <string_view>
#include <unordered_map>

struct ViewportData;
struct RenderRequest;
struct CameraData;

class Projection;

class Renderer : public SystemBase
{
	MCLASS(Renderer, SystemBase)

public:
	Renderer(RendererServerConfig config);
	~Renderer();

	void Startup() override;
	void Shutdown() override;
	void BeginFrame() override;
	void EndFrame() override;
	void CreateRenderingContext();

	// Per-Viewport resource lifetime:
	// 1) Create lazily before the first render.
	// 2) Resize only this Viewport's targets.
	// 3) Destroy before the owning Viewport or Renderer shuts down.
	void RenderViewport(ViewportData* viewport, CameraData* camera);
	void ResizeViewport(ViewportData* viewport, IntVec2 dimensions);
	void DestroyViewportResources(ViewportData* viewport);
	void CopyTextureToBackBuffer(RID colorTexture);

	ShaderData* CreateShader(
		std::string const& shaderName, std::string const& shaderSource, std::string const& shaderSourcePath = {});
	Ref<ShaderResource> GetBuiltinShaderResource(std::string const& shaderName, std::string_view shaderSource, ShaderConfig config = {});

	RID CreateGPUTexture(char const* name, IntVec2 dimensions, int bytesPerTexel, uint8_t const* texelData);
	RID CreateRenderTargetTexture(char const* name, IntVec2 dimensions);
	RID CreateDepthStencilTexture(char const* name, IntVec2 dimensions);
	void        DestroyTexture(RID texture);

	VertexBuffer*   CreateVertexBuffer(const unsigned int size, unsigned int stride);
	VertexBuffer*   CreateVertexBuffer(void const* data, const unsigned int byteSize, unsigned int stride);
	ConstantBuffer* CreateConstantBuffer(const unsigned int size);
	IndexBuffer*    CreateIndexBuffer(const unsigned int size);
	IndexBuffer*    CreateIndexBuffer(void const* data, const unsigned int byteSize, const unsigned int stride);

	void UpdateVertexBuffer(VertexBuffer* vertexBuffer, void const* data, unsigned int byteSize);

	void CopyCPUToGPU(const void* data, unsigned int size, VertexBuffer* vertexBuffer);
	void CopyCPUToGPU(const void* data, unsigned int size, ConstantBuffer* constantBuffer);
	void CopyCPUToGPU(const void* data, unsigned int size, IndexBuffer* indexBuffer);
	void BindConstantBuffer(ConstantBuffer* constantBuffer, int slot);

	void BindBackBuffer();
	void ResizeBackBuffer(IntVec2 newDimensions);

	void SetViewport(IntVec2 dimensions, IntVec2 topLeft = IntVec2::Zero);
	void ClearSceneTargets(ViewportData* viewport);

	static void BindMethods();

private:
	void ExecuteRenderRequest(RenderRequest const& request);

	void PrepareConstants(ViewportData const* viewport, Projection const& projection);
	void RenderOpaque(ViewportData* viewport);
	void RenderSkybox(ViewportData const* viewport);
	void RenderPostProcess(ViewportData* viewport, Projection const& projection);
	void RenderUI(ViewportData const* viewport);

private:
	RendererServerConfig m_config;
	RenderBackend*       m_renderBackend = nullptr;

	ConstantBuffer* m_materialParameterBuffer         = nullptr;
	unsigned int    m_materialParameterBufferCapacity = 0;

	RID m_postProcessCopyShader = RID::Invalid;
	RID m_defaultWhiteTexture = RID::Invalid;
	RID m_defaultMagentaTexture = RID::Invalid;
	RID m_defaultNormalTexture = RID::Invalid;
	RID m_defaultSGETexture = RID::Invalid;

};
