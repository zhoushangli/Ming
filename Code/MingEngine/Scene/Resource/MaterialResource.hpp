#pragma once

#include "MingEngine/Core/IO/Resource.hpp"
#include "MingEngine/Core/Render/Color.hpp"
#include "MingEngine/Engine/Render/RenderTypes.hpp"
#include "MingEngine/Scene/Resource/ShaderResource.hpp"
#include "MingEngine/Scene/Resource/TextureResource.hpp"

#include <unordered_map>

class RenderServer;
class EditorUI;

class MaterialResource : public Resource
{
	MCLASS(MaterialResource, Resource)

	friend class RenderServer;
	friend class EditorUI;

public:
	~MaterialResource() override;

	MaterialResource(MaterialResource const&)            = delete;
	MaterialResource& operator=(MaterialResource const&) = delete;

	bool MoveFrom(Resource&& other) override;
	RID GetMaterialRID() const { return m_materialRID; }

protected:
	MaterialResource() = default;
	static void BindMethods() {}

	virtual void        PrepareShader() {}
	void                SetShaderResource(Ref<ShaderResource> const& value);
	Ref<ShaderResource> GetShaderResource() const { return m_shaderResource; }
	bool                SetParameter(String const& name, Variant const& value);
	Variant             GetParameter(String const& name);
	bool                HasParameterOverride(String const& name);
	bool                ClearParameterOverride(String const& name);

	void SetSamplerMode(SamplerMode value);

private:
	void UpdateShaderCache();
	void CopyFrom(MaterialResource& other);

protected:
	Ref<ShaderResource> m_shaderResource;
	SamplerMode         m_samplerMode    = SamplerMode::POINT_CLAMP;

private:
	RID      m_materialRID    = RID::Invalid;
	uint64_t m_renderRevision = 1;

	Ref<ShaderResource>                     m_parameterShader;
	uint64_t                                m_shaderRevision = 0;
	std::unordered_map<std::string, Variant> m_parameters;
	std::unordered_map<std::string, Variant> m_parameterOverrides;
};
