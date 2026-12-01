#include "MingEngine/Scene/Resource/MaterialResource.hpp"

#include "MingEngine/Core/ErrorWarningAssert.hpp"

#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"

#include <utility>
#include "MingEngine/Core/Object/ClassDatabase.hpp"
#include "MingEngine/Core/Object/Callable.hpp"

void MaterialResource::BindMethods()
{
	ClassDatabase::BindMethod("OnShaderChanged", &MaterialResource::OnShaderChanged, {});
}

MaterialResource::~MaterialResource()
{
	if (m_shaderResource.IsValid())
	{
		m_shaderResource->Disconnect("changed", Callable(this, "OnShaderChanged"));
	}

	if (g_engine != nullptr && g_engine->m_renderServer != nullptr)
	{
		g_engine->m_renderServer->MaterialFree(m_materialRID);
	}
}

void MaterialResource::CopyFrom(MaterialResource& other)
{
	other.UpdateShaderCache();
	m_parameters         = other.m_parameters;
	m_parameterOverrides = other.m_parameterOverrides;
	m_samplerMode        = other.m_samplerMode;
	if (m_shaderResource == other.m_shaderResource)
	{
		OnShaderChanged();
	}
	else
	{
		SetShaderResource(other.m_shaderResource);
	}
}

bool MaterialResource::MoveFrom(Resource&& other)
{
	auto* material = dynamic_cast<MaterialResource*>(&other);
	if (material == nullptr || material == this || material->GetClassName() != GetClassName())
	{
		return false;
	}

	m_name               = std::move(material->m_name);
	m_virtualPath        = std::move(material->m_virtualPath);
	m_sourceFilePath     = std::move(material->m_sourceFilePath);
	CopyFrom(*material);

	return true;
}

void MaterialResource::SetShaderResource(Ref<ShaderResource> const& value)
{
	if (m_shaderResource == value)
	{
		return;
	}

	if (m_shaderResource.IsValid())
	{
		m_shaderResource->Disconnect("changed", Callable(this, "OnShaderChanged"));
	}
	m_shaderResource = value;
	if (m_shaderResource.IsValid())
	{
		m_shaderResource->Connect("changed", Callable(this, "OnShaderChanged"));
	}
	OnShaderChanged();
}

void MaterialResource::OnShaderChanged()
{
	m_shaderCacheDirty = true;
	m_renderDirty = true;
	NotifyPropertyListChanged();
}

void MaterialResource::UpdateShaderCache()
{
	if (!m_shaderCacheDirty)
	{
		return;
	}

	m_renderDirty = true;
	m_shaderCacheDirty = false;
	auto previous     = std::move(m_parameterOverrides);
	m_parameterOverrides.clear();
	m_parameters.clear();
	if (m_shaderResource.IsValid())
	{
		for (MShaderUniform const& uniform : m_shaderResource->GetUniforms())
		{
			auto found = previous.find(uniform.m_name);
			if (found != previous.end() && uniform.m_binding == MShaderUniform::Binding::ConstantBuffer)
			{
				if (uniform.m_defaultValue.Is<Color>() && found->second.Is<Vector4>())
				{
					auto const& v = found->second.As<Vector4>();
					found->second = Color(v.x, v.y, v.z, v.w);
				}
				else if (uniform.m_defaultValue.Is<Vector4>() && found->second.Is<Color>())
				{
					auto const& c = found->second.As<Color>();
					found->second = Vector4(c.r, c.g, c.b, c.a);
				}
			}
			if (found != previous.end() && found->second.GetType() == uniform.m_defaultValue.GetType())
			{
				m_parameterOverrides.emplace(uniform.m_name, found->second);
			}
			m_parameters.emplace(
				uniform.m_name,
				found != previous.end() && found->second.GetType() == uniform.m_defaultValue.GetType()
					? found->second
					: uniform.m_defaultValue);
		}
	}
}

bool MaterialResource::SetParameter(String const& name, Variant const& value)
{
	UpdateShaderCache();
	auto found = m_parameters.find(name.ToUtf8());
	if (found == m_parameters.end() || found->second.GetType() != value.GetType())
	{
		ERR_PRINT("Unknown material parameter or mismatched type: " + name.ToUtf8());
		return false;
	}
	if (value.GetType() == Variant::Type::ObjectPtr && value.As<Object*>() != nullptr
		&& dynamic_cast<TextureResource*>(value.As<Object*>()) == nullptr)
	{
		ERR_PRINT("Material texture parameter requires a TextureResource.");
		return false;
	}
	m_parameterOverrides[name.ToUtf8()] = value.GetType() == Variant::Type::ObjectPtr ? Variant::FromRef(value.As<Object*>()) : value;
	if (found->second != value)
	{
		m_renderDirty = true;
		found->second = value.GetType() == Variant::Type::ObjectPtr ? Variant::FromRef(value.As<Object*>()) : value;
	}
	return true;
}

Variant MaterialResource::GetParameter(String const& name)
{
	UpdateShaderCache();
	auto found = m_parameters.find(name.ToUtf8());
	if (found == m_parameters.end())
	{
		ERR_PRINT("Unknown material parameter: " + name.ToUtf8());
		return Variant();
	}
	return found->second;
}

bool MaterialResource::HasParameterOverride(String const& name)
{
	UpdateShaderCache();
	return m_parameterOverrides.find(name.ToUtf8()) != m_parameterOverrides.end();
}

bool MaterialResource::ClearParameterOverride(String const& name)
{
	UpdateShaderCache();
	if (m_shaderResource.IsValid())
	{
		for (auto const& uniform : m_shaderResource->GetUniforms())
		{
			if (uniform.m_name == name.ToUtf8())
			{
				m_renderDirty = true;
				m_parameterOverrides.erase(uniform.m_name);
				m_parameters[uniform.m_name] = uniform.m_defaultValue;
				return true;
			}
		}
	}
	return false;
}

void MaterialResource::SetSamplerMode(SamplerMode value)
{
	ERR_FAIL_COND_MSG(static_cast<int>(value) < 0 || value >= SamplerMode::COUNT, "Invalid SamplerMode.");
	if (m_samplerMode != value)
	{
		m_renderDirty = true;
		m_samplerMode = value;
	}
}
