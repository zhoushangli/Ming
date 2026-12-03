#pragma once

#include "MingEngine/Engine/Render/RenderContext.hpp"
#include "MingEngine/Scene/Resource/ShaderResource.hpp"

#include <map>
#include <unordered_map>

class RenderServer;

class RenderStorage
{
	friend class RenderServer;

private:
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

	std::map<RID, ObjectID> m_materialSources;
	std::vector<RID>        m_transientMaterials;

	RID m_copyShader            = RID::Invalid;
	RID m_shadowCastShader      = RID::Invalid;
	RID m_defaultWhiteTexture   = RID::Invalid;
	RID m_defaultMagentaTexture = RID::Invalid;
	RID m_defaultNormalTexture  = RID::Invalid;
	RID m_defaultSGETexture     = RID::Invalid;

	Ref<ShaderResource>   m_defaultUnlit;
	Ref<ShaderResource>   m_defaultUI;
	Ref<ShaderResource>   m_defaultLit;
	Ref<MaterialResource> m_defaultMaterial;
	Ref<MaterialResource> m_defaultMaterial2D;

	std::unordered_map<std::string, Ref<ShaderResource>> m_builtinShaderResources;
};
