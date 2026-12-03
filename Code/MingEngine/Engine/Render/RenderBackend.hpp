#pragma once

#include "MingEngine/Engine/Application/EngineBuildPreferences.hpp"

#include "MingEngine/Core/IO/Image.hpp"
#include "MingEngine/Core/Math/IntVec2.hpp"
#include "MingEngine/Core/Math/Matrix4x4.hpp"
#include "MingEngine/Engine/Render/PostProcessChain.hpp"
#include "MingEngine/Engine/Render/RenderTypes.hpp"
#include "MingEngine/Engine/Render/RenderContext.hpp"
#include "MingEngine/Engine/Render/TextureBindingSlots.hpp"

#include <string>
#include <vector>

class Projection;
struct TextureData;

class VertexBuffer;
class IndexBuffer;
class ConstantBuffer;

struct Vector2;
struct Color;
struct Vertex;

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;
struct ID3DUserDefinedAnnotation;
struct ID3D11RenderTargetView;
struct ID3D11VertexShader;
struct ID3D11PixelShader;
struct ID3D11InputLayout;
struct ID3D11Buffer;
struct ID3D11RasterizerState;
struct ID3D11BlendState;
struct ID3D11SamplerState;
struct ID3D11Texture2D;
struct ID3D11DepthStencilView;
struct ID3D11DepthStencilState;
struct ID3D11ShaderResourceView;
struct D3D11_TEXTURE2D_DESC;
struct D3D11_SUBRESOURCE_DATA;
struct D3D11_RENDER_TARGET_VIEW_DESC;
struct D3D11_SHADER_RESOURCE_VIEW_DESC;
struct D3D11_DEPTH_STENCIL_VIEW_DESC;

ShaderData* ResolveShader(RID shader);
TextureData* ResolveTexture(RID texture);

class RenderBackend
{
public:
	RenderBackend(RendererServerConfig config);
	~RenderBackend();

	RenderBackend(RenderBackend const&) = delete;
	RenderBackend& operator=(RenderBackend const&) = delete;

	// Lifetime and frame loop
	void Startup();
	void Shutdown();
	void BeginFrame();
	void EndFrame();
	void CreateRenderingContext();

	// We still need bind camera
	// because we need to bind both world camera and UI camera in one render
	void BindCamera(Projection const& projection);

	bool BindMaterial(MaterialData const* material);

	void ClearScreen(Color const& clearColor);
	void SetBlendMode(BlendMode blendMode);
	void SetRasterizerMode(RasterizerMode rasterizerMode);
	void SetDepthMode(DepthMode depthMode);
	void SetStatesIfChanged();

	// Draw entry points
	void DrawVertexArray(int numVertexes, Vertex const* vertexes);
	void DrawVertexArray(std::vector<Vertex> const& verts);
	void DrawVertexArray(std::vector<Vertex> const& verts, std::vector<unsigned int> const& vertIndexs);
	void DrawVertexBuffer(VertexBuffer* vertexBuffer);
	void DrawIndexedVertexBuffer(VertexBuffer* vertexBuffer, IndexBuffer* indexBuffer);
	uint64_t GetDrawCallCount() const { return m_drawCallCount; }
	uint64_t GetGeometryUploadCount() const { return m_geometryUploadCount; }

	// High-level bind helpers used by gameplay/render features
	void BindTexture(TextureData* textureOrNull);
	void BindTexture(TextureData* textureOrNull, unsigned int slot);
	void BindTexture(RID texture, unsigned int slot) { BindTexture(ResolveTexture(texture), slot); }
	void BindSampler(SamplerMode samplerMode, unsigned int slot = 0);
	void BindShader(ShaderData* shader);

	void            BindConstantBuffer(ConstantBuffer* constantBuffer, int slot);
	ConstantBuffer* GetBuiltinConstantBuffer(BuiltinConstantBufferType id);

	// GPU resource creation
	ShaderData* CreateShader(
		std::string const& shaderName, std::string const& shaderSource, std::string const& shaderSourcePath);

	TextureData* CreateGPUTexture(char const* name, IntVec2 dimensions, int bytesPerTexel, uint8_t const* texelData);
	TextureData* CreateRenderTargetTexture(char const* name, IntVec2 dimensions);
	TextureData* CreateDepthStencilTexture(char const* name, IntVec2 dimensions);
	void        DestroyTexture(TextureData* texture);

	VertexBuffer*   CreateVertexBuffer(const unsigned int size, unsigned int stride);
	VertexBuffer*   CreateVertexBuffer(void const* data, const unsigned int size, unsigned int stride);
	ConstantBuffer* CreateConstantBuffer(const unsigned int size);
	IndexBuffer*    CreateIndexBuffer(const unsigned int size);
	IndexBuffer*    CreateIndexBuffer(void const* data, const unsigned int size, unsigned int stride);

	// CPU -> GPU uploads
	void CopyCPUToGPU(const void* data, unsigned int size, VertexBuffer* vertexBuffer);
	void CopyCPUToGPU(const void* data, unsigned int size, ConstantBuffer* constantBuffer);
	void CopyCPUToGPU(const void* data, unsigned int size, IndexBuffer* indexBuffer);

	// Post-process pass management
	void BeginEvent(std::string const& eventName);
	void EndEvent();

	ID3D11Device*        GetD3DDevice() const;
	ID3D11DeviceContext* GetD3DDeviceContext() const;
	void                 SetViewport(IntVec2 dimensions, IntVec2 topLeft = IntVec2::Zero);
	void                 ResizeBackBuffer(IntVec2 newDimensions);
	void                 ClearRenderTarget(TextureData* renderTarget, Color const& clearColor);
	void ClearRenderTarget(RID target, Color const& color) { ClearRenderTarget(ResolveTexture(target), color); }
	void                 ClearDepthStencil(TextureData* depthTexture);
	void ClearDepthStencil(RID target) { ClearDepthStencil(ResolveTexture(target)); }
	void                 BindRenderTargets(TextureData* colorTarget, TextureData* depthTarget, TextureData* normalTarget);
	void BindRenderTargets(RID color, RID depth, RID normal) { BindRenderTargets(ResolveTexture(color), ResolveTexture(depth), ResolveTexture(normal)); }
	void                 BindRenderTarget(TextureData* colorTarget, TextureData* depthTarget = nullptr);
	void BindRenderTarget(RID color, RID depth = RID::Invalid) { BindRenderTarget(ResolveTexture(color), ResolveTexture(depth)); }
	void                 BindPostProcessInputs(TextureData* colorInput, TextureData* depthInput, TextureData* normalInput);
	void BindPostProcessInputs(RID color, RID depth, RID normal) { BindPostProcessInputs(ResolveTexture(color), ResolveTexture(depth), ResolveTexture(normal)); }
	void                 DrawFullscreenTriangle(ShaderData* shader, wchar_t const* eventName, bool depthReadOnly = false);
	void DrawFullscreenTriangle(RID shader, wchar_t const* eventName)
	{
		ShaderData* data = ResolveShader(shader);
		if (data != nullptr)
		{
			DrawFullscreenTriangle(data, eventName);
		}
	}

	void                 UnbindAllShaderResourceViews();
	void                 UnbindMaterialTextures();
	void                 BindBackBuffer();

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

private:
	void ReleaseMaterialResources();

	// Texture cache internals
	TextureData* CreateTextureFromFile(char const* fileDataPath);

	// ShaderData creation internals
	bool CompileShaderToByteCode(
		std::vector<unsigned char>& outByteCode,
		char const*                 shaderPhysicalPath,
		char const*                 source,
		char const*                 entryPoint,
		char const*                 target);

	// Low-level buffer binding to D3D context
	void BindVertexBuffer(VertexBuffer* vertexBuffer);
	void BindIndexBuffer(IndexBuffer* indexBuffer);

	TextureData* CreateTextureInternal(
		char const*                            name,
		IntVec2                                dimensions,
		D3D11_TEXTURE2D_DESC const*            textureDesc,
		D3D11_SUBRESOURCE_DATA const*          initialData,
		D3D11_RENDER_TARGET_VIEW_DESC const*   rtvDesc = nullptr,
		D3D11_SHADER_RESOURCE_VIEW_DESC const* srvDesc = nullptr,
		D3D11_DEPTH_STENCIL_VIEW_DESC const*   dsvDesc = nullptr);

private:
	RendererServerConfig m_config;

	TextureData* m_defaultBlackTexture = nullptr;

	VertexBuffer*   m_currentVertexBuffer                                           = nullptr;
	IndexBuffer*    m_currentIndexBuffer                                            = nullptr;
	ConstantBuffer* m_builtinConstantBuffers[(int)BuiltinConstantBufferType::Count] = {};

	ID3D11Device*              m_d3dDevice           = nullptr;
	ID3D11DeviceContext*       m_d3dDeviceContext    = nullptr;
	IDXGISwapChain*            m_d3dSwapChain        = nullptr;
	ID3D11RenderTargetView*    m_d3dRenderTargetView = nullptr;
	ID3DUserDefinedAnnotation* m_d3dAnnotation       = nullptr;
	TextureData*                m_backBufferTexture   = nullptr;

	ID3D11BlendState* m_currentBlendState                  = nullptr;
	BlendMode         m_desiredBlendMode                   = BlendMode::ALPHA;
	ID3D11BlendState* m_blendStates[(int)BlendMode::COUNT] = {};

	ID3D11SamplerState* m_currentSamplerStates[PostProcessTextureSlot::MaxSamplerSlots] = {};
	ID3D11SamplerState* m_samplerStates[(int)(SamplerMode::COUNT)]                      = {};

	ID3D11RasterizerState* m_currentRasterizerState                         = nullptr;
	RasterizerMode         m_desiredRasterizerMode                          = RasterizerMode::SOLID_CULL_BACK;
	ID3D11RasterizerState* m_rasterizerStates[(int)(RasterizerMode::COUNT)] = {};

	ID3D11DepthStencilState* m_currentDepthStencilState                    = nullptr;
	DepthMode                m_desiredDepthMode                            = DepthMode::READ_WRITE_LESS_EQUAL;
	ID3D11DepthStencilState* m_depthStencilStates[(int)(DepthMode::COUNT)] = {};

	std::vector<uint8_t> m_vertexShaderByteCode;
	std::vector<uint8_t> m_fragmentShaderByteCode;

	uint64_t        m_drawCallCount = 0;
	uint64_t        m_geometryUploadCount = 0;
	ConstantBuffer* m_materialParameterBuffer = nullptr;
	unsigned int    m_materialParameterBufferCapacity = 0;

#if defined(ENGINE_DEBUG_RENDER)
	void* m_dxgiDebug       = nullptr;
	void* m_dxgiDebugModule = nullptr;
#endif
};
