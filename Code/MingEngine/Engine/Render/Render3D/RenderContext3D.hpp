#pragma once

#include "MingEngine/Core/Math/Matrix4x4.hpp"
#include "MingEngine/Engine/Render/PostProcessChain.hpp"
#include "MingEngine/Scene/Resource/MaterialResource.hpp"

#include <vector>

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

struct Viewport3DData
{
public:
	struct LightInstance
	{
		Instance3D* m_instance  = nullptr;
		LightData*  m_lightData = nullptr;
	};

public:
	RID              m_camera             = RID::Invalid;
	RID              m_scenario           = RID::Invalid;
	RID              m_sceneColorTexture  = RID::Invalid;
	RID              m_sceneDepthTexture  = RID::Invalid;
	RID              m_sceneNormalTexture = RID::Invalid;
	RID              m_mainLightShadowMap = RID::Invalid;
	
	RID              m_pingTexture        = RID::Invalid;
	RID              m_pongTexture        = RID::Invalid;
	PostProcessChain m_postProcessChain;

	LightInstance              m_directionalLight;
	std::vector<LightInstance> m_pointLights;
};
