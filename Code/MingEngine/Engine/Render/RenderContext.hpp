#pragma once

#include "MingEngine/Core/Math/AABB2.hpp"
#include "MingEngine/Core/Math/IntVec2.hpp"
#include "MingEngine/Core/Math/Matrix4x4.hpp"
#include "MingEngine/Core/Math/Rect2.hpp"
#include "MingEngine/Core/Render/Color.hpp"
#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Core/Render/RID.hpp"
#include "MingEngine/Engine/Render/Render2D/RenderContext2D.hpp"
#include "MingEngine/Engine/Render/Render3D/RenderContext3D.hpp"
#include "MingEngine/Engine/Render/RenderTypes.hpp"
#include "MingEngine/Engine/Render/TextureBindingSlots.hpp"
#include "MingEngine/Engine/Render/VertexBuffer.hpp"
#include "MingEngine/Scene/Resource/MaterialResource.hpp"
#include "MingEngine/Scene/Resource/TextureResource.hpp"

#include "MingEngine/Engine/Render/Projection.hpp"

#include <optional>
#include <array>
#include <vector>

class IndexBuffer;
struct ShaderData;
struct TextureData;
class VertexBuffer;

struct ID3D11VertexShader;
struct ID3D11PixelShader;
struct ID3D11InputLayout;
struct ID3D11Texture2D;
struct ID3D11ShaderResourceView;
struct ID3D11RenderTargetView;
struct ID3D11DepthStencilView;

struct ShaderData
{
public:
	explicit ShaderData(ShaderConfig const& config = {});
	~ShaderData();

	ShaderData(ShaderData const&)            = delete;
	ShaderData& operator=(ShaderData const&) = delete;

	std::string const& GetName() const;
	void               Swap(ShaderData& other);

public:
	ShaderConfig        m_config;
	ID3D11VertexShader* m_vertexShader   = nullptr;
	ID3D11PixelShader*  m_fragmentShader = nullptr;
	ID3D11InputLayout*  m_inputLayout    = nullptr;
};

struct TextureData
{
public:
	TextureData();
	~TextureData();

	TextureData(TextureData const&)            = delete;
	TextureData& operator=(TextureData const&) = delete;

	void                      Swap(TextureData& other);
	IntVec2                   GetDimensions() const { return m_dimensions; }
	std::string const&        GetImageFilePath() const { return m_name; }
	ID3D11ShaderResourceView* GetShaderResourceView() const { return m_shaderResourceView; }
	ID3D11RenderTargetView*   GetRenderTargetView() const { return m_renderTargetView; }
	ID3D11DepthStencilView*   GetDepthStencilView() const { return m_depthStencilView; }

public:
	std::string               m_name;
	IntVec2                   m_dimensions;
	ID3D11ShaderResourceView* m_shaderResourceView = nullptr;
	ID3D11RenderTargetView*   m_renderTargetView   = nullptr;
	ID3D11DepthStencilView*   m_depthStencilView   = nullptr;
	ID3D11Texture2D*          m_texture            = nullptr;
};

struct MaterialTextureBinding
{
	unsigned int m_slot        = 0;
	RID          m_texture     = RID::Invalid;
	SamplerMode  m_samplerMode = SamplerMode::POINT_CLAMP;
};

struct MaterialData
{
	RID                                 m_shader = RID::Invalid;
	Color                               m_tint   = Color::White;
	std::vector<unsigned char>          m_parameterBytes;
	std::vector<MaterialTextureBinding> m_textures;
};

// Supplies the Canvas image independently of material parameters; an invalid RID uses white.
// e.g. a text rectangle supplies its glyph texture, while a solid rectangle uses RID::Invalid.
struct CanvasDrawData
{
	RID         m_diffuseTexture = RID::Invalid;
	SamplerMode m_samplerMode    = SamplerMode::POINT_CLAMP;
};

struct RenderRequest
{
public:
	// A missing vertex buffer represents an intentionally empty request.
	// e.g. an invisible Instance3D returns a request for which IsValid() is false.
	bool IsValid() const { return m_vertexBuffer != nullptr; }

public:
	RenderRequestPass m_pass           = RenderRequestPass::Opaque;
	int               m_renderPriority = 0; // Lower numbers render first.

	Matrix4x4 m_modelToWorld = Matrix4x4::Identity;

	VertexBuffer*                       m_vertexBuffer = nullptr;
	IndexBuffer*                        m_indexBuffer  = nullptr;
	RID                                 m_material     = RID::Invalid;
	std::optional<CanvasDrawData>        m_canvas;
};

// One registered GPU buffer the RenderServer owns, addressed by a VertexBuffer RID.
// e.g. MeshCreate() stores its upload here and MeshFree() releases the RID again
struct VertexBufferData
{
	VertexBuffer* m_vertexBuffer = nullptr;
};

// One registered GPU buffer the RenderServer owns, addressed by an IndexBuffer RID.
// e.g. MeshCreate() stores its upload here and MeshFree() releases the RID again
struct IndexBufferData
{
	IndexBuffer* m_indexBuffer = nullptr;
};

// How a camera projects onto the clip space it renders with.
// e.g. CameraSetPerspective() writes Perspective and CameraSetOrthographic() writes Orthographic
enum class CameraMode
{
	Orthographic,
	Perspective,
};

// Minimal camera state addressed by one Camera RID on the RenderServer.
// e.g. CameraSet*() writes these fields and Projection turns them into matrices
struct CameraData
{
	CameraMode m_mode = CameraMode::Perspective;

	Matrix4x4 m_cameraToWorld = Matrix4x4::Identity;

	float m_nearZ = 0.1f;
	float m_farZ  = 100.f;

	// Vertical FOV in degrees, meaningful for Perspective cameras only.
	float m_fovDegrees = 60.f;

	// Vertical extent in world units, meaningful for Orthographic cameras only.
	float m_size = 1.f;
};

// Shared output and request queues for one registered Viewport.
// e.g. RenderServer renders m_render3D and m_render2D into m_viewportOutputTexture
struct ViewportData
{
public:
	using RenderRequestArray = std::array<std::vector<RenderRequest>, (int)RenderRequestPass::Count>;

public:
	bool m_active = false;
	bool m_presentToScreen = false;
	IntVec2 m_outputResolution = IntVec2::Zero;
	AABB2 m_outputRect = AABB2::Unit;
	Color m_clearColor = Color(47.f / 255.f, 54.f / 255.f, 65.f / 255.f, 1.f);
	RID m_viewportOutputTexture = RID::Invalid;

	Viewport2DData m_render2D;
	Viewport3DData m_render3D;
	RenderRequestArray m_renderRequests;
};

class RenderServer;
class RenderBackend;

struct RenderFrameData
{
	ViewportData::RenderRequestArray const* m_renderRequests = nullptr;
	RID m_copyShader = RID::Invalid;
	RID m_shadowCastShader = RID::Invalid;
	RID m_defaultWhite = RID::Invalid;
	RID m_defaultNormal = RID::Invalid;

	RID m_sceneColor = RID::Invalid;
	RID m_sceneDepth = RID::Invalid;
	RID m_sceneNormal = RID::Invalid;
	RID m_output = RID::Invalid;

	Matrix4x4 m_mainLightTransform = Matrix4x4::Identity;
	RID m_mainLightShadowMap = RID::Invalid;
	bool m_hasMainLight = false;
};
