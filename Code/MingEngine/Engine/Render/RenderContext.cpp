#include "MingEngine/Engine/Render/RenderContext.hpp"

#include <d3d11.h>

ShaderData::ShaderData(const ShaderConfig& config) : m_config(config)
{
}

ShaderData::~ShaderData()
{
	if (m_inputLayout)
	{
		m_inputLayout->Release();
		m_inputLayout = nullptr;
	}

	if (m_fragmentShader)
	{
		m_fragmentShader->Release();
		m_fragmentShader = nullptr;
	}

	if (m_vertexShader)
	{
		m_vertexShader->Release();
		m_vertexShader = nullptr;
	}
}

const std::string& ShaderData::GetName() const
{
	return m_config.m_name;
}

void ShaderData::Swap(ShaderData& other)
{
	std::swap(m_config, other.m_config);
	std::swap(m_vertexShader, other.m_vertexShader);
	std::swap(m_fragmentShader, other.m_fragmentShader);
	std::swap(m_inputLayout, other.m_inputLayout);
}

TextureData::TextureData()
{
}

TextureData::~TextureData()
{
	if (m_renderTargetView)
	{
		m_renderTargetView->Release();
		m_renderTargetView = nullptr;
	}

	if (m_shaderResourceView)
	{
		m_shaderResourceView->Release();
		m_shaderResourceView = nullptr;
	}

	if (m_depthStencilView)
	{
		m_depthStencilView->Release();
		m_depthStencilView = nullptr;
	}

	if (m_texture)
	{
		m_texture->Release();
		m_texture = nullptr;
	}
}

void TextureData::Swap(TextureData& other)
{
	std::swap(m_name, other.m_name);
	std::swap(m_dimensions, other.m_dimensions);
	std::swap(m_texture, other.m_texture);
	std::swap(m_shaderResourceView, other.m_shaderResourceView);
	std::swap(m_renderTargetView, other.m_renderTargetView);
	std::swap(m_depthStencilView, other.m_depthStencilView);
}
