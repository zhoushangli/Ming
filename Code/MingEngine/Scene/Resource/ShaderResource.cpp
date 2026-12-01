#include "MingEngine/Scene/Resource/ShaderResource.hpp"

#include <utility>
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"

ShaderResource::~ShaderResource()
{
	if (g_engine != nullptr && g_engine->m_renderServer != nullptr)
	{
		g_engine->m_renderServer->ShaderFree(m_shaderRID);
	}
}

bool ShaderResource::MoveFrom(Resource&& other)
{
	ShaderResource* otherShader = dynamic_cast<ShaderResource*>(&other);
	if (otherShader == nullptr || otherShader == this)
	{
		return false;
	}
	if (m_shaderRID.IsValid() && !otherShader->m_shaderRID.IsValid())
	{
		return false;
	}

	m_name           = std::move(otherShader->m_name);
	m_virtualPath    = std::move(otherShader->m_virtualPath);
	m_sourceFilePath = std::move(otherShader->m_sourceFilePath);

	RenderServer* server = g_engine != nullptr ? g_engine->m_renderServer : nullptr;
	if (server != nullptr && m_shaderRID.IsValid() && otherShader->m_shaderRID.IsValid())
	{
		server->ShaderReplace(m_shaderRID, otherShader->m_shaderRID);
		otherShader->m_shaderRID = RID::Invalid;
	}
	else
	{
		if (server != nullptr)
		{
			server->ShaderFree(m_shaderRID);
		}
		m_shaderRID = otherShader->m_shaderRID;
		otherShader->m_shaderRID = RID::Invalid;
	}
	m_uniforms = std::move(otherShader->m_uniforms);
	EmitChanged();

	return true;
}

void ShaderResource::SetUniforms(std::vector<MShaderUniform> uniforms)
{
	for (auto& uniform : uniforms)
	{
		if (uniform.m_hint == PropertyInfo::Hint::Color && uniform.m_defaultValue.Is<Vector4>())
		{
			auto const& v = uniform.m_defaultValue.As<Vector4>();
			uniform.m_defaultValue = Color(v.x, v.y, v.z, v.w);
		}
		else if (uniform.m_hint != PropertyInfo::Hint::Color && uniform.m_defaultValue.Is<Color>()
			&& uniform.m_binding == MShaderUniform::Binding::ConstantBuffer)
		{
			auto const& c = uniform.m_defaultValue.As<Color>();
			uniform.m_defaultValue = Vector4(c.r, c.g, c.b, c.a);
		}
	}

	m_uniforms = std::move(uniforms);
	EmitChanged();
}

void ShaderResource::SetShaderRID(RID shader)
{
	if (m_shaderRID == shader)
	{
		return;
	}
	if (g_engine != nullptr && g_engine->m_renderServer != nullptr)
	{
		g_engine->m_renderServer->ShaderFree(m_shaderRID);
	}
	m_shaderRID = shader;
	EmitChanged();
}
