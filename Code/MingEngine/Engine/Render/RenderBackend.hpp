#pragma once

#include "MingEngine/Core/Math/IntVec2.hpp"
#include "MingEngine/Engine/Render/RenderTypes.hpp"

#include "MingEngine/Core/Render/RID.hpp"

#include <string>
#include <vector>

class Projection;
struct TextureData;
struct ShaderData;
struct MaterialData;
struct MaterialTextureBinding;
class VertexBuffer;
class IndexBuffer;
class ConstantBuffer;

ShaderData* ResolveShader(RID shader);
TextureData* ResolveTexture(RID texture);

struct Color;

class RenderBackend
{
public:
	virtual ~RenderBackend() = default;

	virtual void Startup()                = 0;
	virtual void Shutdown()               = 0;
	virtual void BeginFrame()             = 0;
	virtual void EndFrame()               = 0;
	virtual void CreateRenderingContext() = 0;

	bool BindMaterial(
		MaterialData const& material,
		std::vector<MaterialTextureBinding> const& textureOverrides,
		RID defaultWhite, RID defaultNormal, RID defaultSGE);

	virtual void BindCamera(Projection const& projection) = 0;

	virtual void SetBlendMode(BlendMode mode)           = 0;
	virtual void SetRasterizerMode(RasterizerMode mode) = 0;
	virtual void SetDepthMode(DepthMode mode)           = 0;

	virtual void DrawVertexBuffer(VertexBuffer* buffer)                                = 0;
	virtual void DrawIndexedVertexBuffer(VertexBuffer* vertices, IndexBuffer* indices) = 0;

	virtual void BindTexture(TextureData* texture, unsigned int slot)  = 0;
	virtual void BindSampler(SamplerMode mode, unsigned int slot = 0) = 0;
	virtual void BindShader(ShaderData* shader)                           = 0;

	virtual void            BindConstantBuffer(ConstantBuffer* buffer, int slot)     = 0;
	virtual ConstantBuffer* GetBuiltinConstantBuffer(BuiltinConstantBufferType type) = 0;

	virtual ShaderData* CreateShader(std::string const& name, std::string const& source, std::string const& sourcePath) = 0;

	virtual TextureData* CreateGPUTexture(
		char const* name, IntVec2 dimensions, int bytesPerTexel, uint8_t const* data) = 0;

	virtual TextureData* CreateRenderTargetTexture(char const* name, IntVec2 dimensions) = 0;
	virtual TextureData* CreateDepthStencilTexture(char const* name, IntVec2 dimensions) = 0;
	virtual void        DestroyTexture(TextureData* texture)                             = 0;

	virtual VertexBuffer* CreateVertexBuffer(unsigned int size, unsigned int stride)                   = 0;
	virtual VertexBuffer* CreateVertexBuffer(void const* data, unsigned int size, unsigned int stride) = 0;

	virtual IndexBuffer* CreateIndexBuffer(unsigned int size)                                        = 0;
	virtual IndexBuffer* CreateIndexBuffer(void const* data, unsigned int size, unsigned int stride) = 0;

	virtual ConstantBuffer* CreateConstantBuffer(unsigned int size) = 0;

	virtual void CopyCPUToGPU(void const* data, unsigned int size, VertexBuffer* buffer)   = 0;
	virtual void CopyCPUToGPU(void const* data, unsigned int size, IndexBuffer* buffer)    = 0;
	virtual void CopyCPUToGPU(void const* data, unsigned int size, ConstantBuffer* buffer) = 0;

	virtual void SetViewport(IntVec2 dimensions, IntVec2 topLeft = IntVec2::Zero) = 0;
	virtual void ResizeBackBuffer(IntVec2 dimensions)                             = 0;

	virtual void ClearRenderTarget(TextureData* target, Color const& color) = 0;
	virtual void ClearDepthStencil(TextureData* depth)                      = 0;

	virtual void BindRenderTargets(TextureData* color, TextureData* depth, TextureData* normal) = 0;
	virtual void BindRenderTarget(TextureData* color, TextureData* depth = nullptr)            = 0;

	virtual void BindPostProcessInputs(TextureData* color, TextureData* depth, TextureData* normal) = 0;
	virtual void DrawFullscreenTriangle(ShaderData* shader, wchar_t const* eventName)                = 0;
	virtual void UnbindAllShaderResourceViews()                                                  = 0;
	virtual void BindBackBuffer()                                                                = 0;

	void BindTexture(RID texture, unsigned int slot) { BindTexture(ResolveTexture(texture), slot); }
	void BindRenderTarget(RID color, RID depth = RID::Invalid) { BindRenderTarget(ResolveTexture(color), ResolveTexture(depth)); }
	void BindRenderTargets(RID color, RID depth, RID normal) { BindRenderTargets(ResolveTexture(color), ResolveTexture(depth), ResolveTexture(normal)); }
	void BindPostProcessInputs(RID color, RID depth, RID normal) { BindPostProcessInputs(ResolveTexture(color), ResolveTexture(depth), ResolveTexture(normal)); }
	void ClearRenderTarget(RID target, Color const& color) { ClearRenderTarget(ResolveTexture(target), color); }
	void ClearDepthStencil(RID target) { ClearDepthStencil(ResolveTexture(target)); }
	void DrawFullscreenTriangle(RID shader, wchar_t const* eventName)
	{
		ShaderData* data = ResolveShader(shader);
		if (data != nullptr)
		{
			DrawFullscreenTriangle(data, eventName);
		}
	}

	template <typename T>
	void UpdateConstantBuffer(ConstantBuffer* buffer, T const& data)
	{
		CopyCPUToGPU(&data, static_cast<unsigned int>(sizeof(T)), buffer);
	}

	template <typename T>
	void UpdateAndBindConstantBuffer(BuiltinConstantBufferType type, T const& data)
	{
		int const       index  = static_cast<int>(type);
		ConstantBuffer* buffer = GetBuiltinConstantBuffer(type);

		UpdateConstantBuffer(buffer, data);
		BindConstantBuffer(buffer, BuiltinConstantBufferDescs[index].slot);
	}
protected:
	void ReleaseMaterialResources();

private:
	ConstantBuffer* m_materialParameterBuffer         = nullptr;
	unsigned int    m_materialParameterBufferCapacity = 0;
};