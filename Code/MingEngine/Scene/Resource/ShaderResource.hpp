#pragma once

#include "MingEngine/Core/IO/Resource.hpp"
#include "MingEngine/Core/Render/RID.hpp"
#include "MingEngine/Engine/Render/MShaderParser.hpp"

class ShaderResource : public Resource
{
	MCLASS(ShaderResource, Resource);

public:
	ShaderResource() = default;
	~ShaderResource() override;

	ShaderResource(ShaderResource const& copy)            = delete;
	ShaderResource& operator=(ShaderResource const& copy) = delete;

	bool IsEmpty() const { return !m_shaderRID.IsValid(); }

	bool MoveFrom(Resource&& other) override;

	RID GetShaderRID() const { return m_shaderRID; }
	void SetShaderRID(RID shader);
	void SetUniforms(std::vector<MShaderUniform> uniforms);
	std::vector<MShaderUniform> const& GetUniforms() const { return m_uniforms; }
	uint64_t GetRevision() const { return m_revision; }

protected:
	static void BindMethods() {}

private:
	RID m_shaderRID = RID::Invalid;
	std::vector<MShaderUniform> m_uniforms;
	uint64_t m_revision = 0;
};
