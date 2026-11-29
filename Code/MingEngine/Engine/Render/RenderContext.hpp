#pragma once

#include "MingEngine/Core/Math/AABB2.hpp"
#include "MingEngine/Core/Math/IntVec2.hpp"
#include "MingEngine/Core/Math/Matrix4x4.hpp"
#include "MingEngine/Core/Math/Rect2.hpp"
#include "MingEngine/Core/Render/Color.hpp"
#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Core/Render/RID.hpp"
#include "MingEngine/Engine/Render/PostProcessChain.hpp"
#include "MingEngine/Engine/Render/RenderTypes.hpp"
#include "MingEngine/Engine/Render/TextureBindingSlots.hpp"
#include "MingEngine/Engine/Render/VertexBuffer.hpp"
#include "MingEngine/Scene/Resource/MaterialResource.hpp"
#include "MingEngine/Scene/Resource/TextureResource.hpp"

#include <array>
#include <vector>

class IndexBuffer;
struct ShaderData;
struct TextureData;
class VertexBuffer;

enum class RenderRequestPass
{
	Skybox,
	Opaque,
	Transparent,
	EditorOverlay,
	UI,
	Count
};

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
	uint64_t                            m_revision       = 0;
	uint64_t                            m_shaderRevision = 0;
};

struct RenderRequest
{
public:
	// One VisualizeInstance produces at most one request.
	// A missing vertex buffer represents an intentionally empty request.
	bool IsValid() const { return m_vertexBuffer != nullptr; }

public:
	RenderRequestPass m_pass           = RenderRequestPass::Opaque;
	int               m_renderPriority = 0; // Lower numbers render first.

	Matrix4x4 m_modelToWorld = Matrix4x4::Identity;

	VertexBuffer*                       m_vertexBuffer = nullptr;
	IndexBuffer*                        m_indexBuffer  = nullptr;
	RID                                 m_material     = RID::Invalid;
	std::vector<MaterialTextureBinding> m_textureOverrides;
};

enum class LightType
{
	Omni,
	Directional,
	Spot,
};

struct LightData
{
	LightType m_type = LightType::Omni;

	Color m_color           = Color::White;
	float m_intensity       = 1.f;
	float m_range           = 1.f;
	float m_attenuation     = 1.f;
	float m_spotAngle       = 45.f;
	float m_spotAttenuation = 1.f;
};

enum class Instance3DBaseType
{
	None,
	Mesh,
	Light,
};

// Registry entry for one registered mesh, addressed by a Mesh RID.
// e.g. MeshCreate() creates one entry and MeshFree() removes it again
// The MeshResource itself is intentionally not stored here, so meshes can unload freely.
struct MeshData
{
	RID m_vertexBufferRID = RID::Invalid;
	RID m_indexBufferRID  = RID::Invalid;

	// Material this mesh draws with, kept alive by the registration.
	// e.g. MeshCreate() copies it from the MeshResource and the request build reads it live
	Ref<MaterialResource> m_materialResource;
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

// One scenario owns the instances that are drawn together.
// e.g. a Viewport holds a Scenario RID and Render() iterates m_instances of that Scenario
struct ScenarioData
{
	std::vector<RID> m_instances;
};

// One render instance: the Base RID decides how the instance is drawn.
// e.g. Instance3DSetBase(instance, meshRID) makes it an Instance3DBaseType::Mesh instance
struct Instance3D
{
	Ref<MaterialResource> m_materialOverride;
	RID                   m_base     = RID::Invalid;
	RID                   m_scenario = RID::Invalid;

	Instance3DBaseType m_baseType = Instance3DBaseType::None;

	Matrix4x4         m_transform      = Matrix4x4::Identity;
	bool              m_visible        = true;
	RenderRequestPass m_renderPass     = RenderRequestPass::Opaque;
	int               m_renderPriority = 0;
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

// All per-viewport render state, addressed by one Viewport RID on the RenderServer.
// e.g. Renderer::RenderViewport() reads the camera, targets, and request buckets from here
struct ViewportData
{
public:
	// Will be filled in pre render stage
	// Collect lights from the scene
	// That's why we use pointers instead of RIDs, to represent their temporary exstence
	using RenderRequestArray = std::array<std::vector<RenderRequest>, (int)RenderRequestPass::Count>;

	struct LightInstance
	{
		Instance3D* m_instance  = nullptr;
		LightData*  m_lightData = nullptr;
	};

public:
	// 1) Game fills cameras, dimensions, requests, lights, and post-process passes.
	// 2) Renderer creates and resizes the GPU textures below.
	// 3) All transient data and GPU resources belong to this Viewport only.
	// m_presentToScreen indicates this viewport should present to the backbuffer
	// Which is like the main viewport
	bool m_active          = false;
	bool m_presentToScreen = false;

	// Camera that renders this viewport; RID::Invalid means UI only.
	// e.g. Camera3D binds itself here on EnterTree via ViewportSetCamera()
	RID              m_camera   = RID::Invalid;
	RID              m_scenario = RID::Invalid;
	std::vector<RID> m_canvasLayers;

	// output resolution indicates the size of the render target
	// output rect indicates the portion of the render target to render to
	IntVec2 m_outputResolution = IntVec2::Zero;
	AABB2   m_outputRect       = AABB2::Unit;
	Color   m_clearColor       = Color(47.f / 255.f, 54.f / 255.f, 65.f / 255.f, 1.f);

	RID              m_viewportOutputTexture = RID::Invalid;
	RID              m_sceneColorTexture     = RID::Invalid;
	RID              m_sceneDepthTexture     = RID::Invalid;
	RID              m_sceneNormalTexture    = RID::Invalid;
	RID              m_pingTexture           = RID::Invalid;
	RID              m_pongTexture           = RID::Invalid;
	PostProcessChain m_postProcessChain;

	LightInstance              m_directionalLight;
	std::vector<LightInstance> m_pointLights;

	RenderRequestArray m_renderRequests;
};

struct CanvasItemData
{
public:
	struct Command
	{
		enum Type
		{
			TYPE_RECT,
			TYPE_TRIANGLES,
		};

		Type          type;
		VertexBuffer* vertexBuffer = nullptr;

		virtual ~Command() { delete vertexBuffer; }
	};

	struct CommandRect : Command
	{
		Rect2 rect;
		Color color           = Color::White;
		RID   texture         = RID::Invalid;
		RID   viewportTexture = RID::Invalid;
		bool  isTiling        = false;

		Rect2 sourceRect;
		bool  hasRegion = false;

		CommandRect() { type = TYPE_RECT; }
	};

	struct CommandTriangles : Command
	{
		CommandTriangles() { type = TYPE_TRIANGLES; }

		std::vector<Vertex> vertices;
	};

public:
	CanvasItemData() = default;

	~CanvasItemData() { ClearCommands(); }

	CanvasItemData(CanvasItemData const&)            = delete;
	CanvasItemData& operator=(CanvasItemData const&) = delete;

	void ClearCommands()
	{
		for (Command* command : m_commands)
		{
			delete command;
		}

		m_commands.clear();
	}

public:
	bool    m_clipChildren     = false;
	Vector2 m_childrenClipSize = Vector2::Zero;
	bool    m_clipContents     = false;
	Vector2 m_clipSize         = Vector2::Zero;

	RID              m_viewport = RID::Invalid;
	RID              m_parent   = RID::Invalid;
	RID              m_layer    = RID::Invalid;
	std::vector<RID> m_children;

	Vector2               m_position = Vector2::Zero;
	Ref<MaterialResource> m_material;
	TextureFilter         m_textureFilter = TextureFilter::Inherit;
	TextureRepeat         m_textureRepeat = TextureRepeat::Inherit;
	bool                  m_visible       = true;
	std::vector<Command*> m_commands;
};

struct CanvasLayerData
{
public:
	CanvasLayerData()  = default;
	~CanvasLayerData() = default;

public:
	RID              m_viewport = RID::Invalid;
	std::vector<RID> m_children;
};
