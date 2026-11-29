#include "MingEngine/Scene/Resource/TextureResource.hpp"

#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"

#include <utility>

TextureResource::~TextureResource()
{
	// The registration is released while the RenderServer still owns the TextureData.
	RenderServer* server = (g_engine != nullptr) ? g_engine->m_renderServer : nullptr;
	if (server != nullptr && m_textureRID.IsValid())
	{
		server->TextureFree(m_textureRID);
		m_textureRID = RID::Invalid;
	}
}

bool TextureResource::IsEmpty() const
{
	return !m_image.IsValid() || !m_image->IsValid();
}

bool TextureResource::MoveFrom(Resource&& other)
{
	auto* source = dynamic_cast<TextureResource*>(&other);
	if (source == nullptr || source == this)
	{
		return false;
	}

	RenderServer* server = g_engine != nullptr ? g_engine->m_renderServer : nullptr;
	if (server != nullptr)
	{
		if (m_textureRID.IsValid())
		{
			if (!server->TextureRefresh(m_textureRID, *source))
			{
				return false;
			}
		}
		else if (source->m_textureRID.IsValid())
		{
			m_textureRID = source->m_textureRID;
			source->m_textureRID = RID::Invalid;
		}
		else
		{
			m_textureRID = server->TextureCreate(*source);
			if (!m_textureRID.IsValid())
			{
				return false;
			}
		}
		server->TextureFree(source->m_textureRID);
		source->m_textureRID = RID::Invalid;
	}

	m_name = std::move(source->m_name);
	m_virtualPath = std::move(source->m_virtualPath);
	m_sourceFilePath = std::move(source->m_sourceFilePath);
	m_image = std::move(source->m_image);
	return true;
}

bool TextureResource::InitGPUResources()
{
	// 1) Nothing can be uploaded while the RenderServer is down.
	// 2) Register the image once and then keep that RID stable across reloads.
	RenderServer* server = (g_engine != nullptr) ? g_engine->m_renderServer : nullptr;
	if (server == nullptr || IsEmpty())
	{
		return false;
	}

	if (m_textureRID.IsValid())
	{
		return server->TextureRefresh(m_textureRID, *this);
	}
	else
	{
		m_textureRID = server->TextureCreate(*this);
	}

	return m_textureRID.IsValid();
}

IntVec2 TextureResource::GetDimensions() const
{
	return m_image.IsValid() ? m_image->GetDimensions() : IntVec2::Zero;
}

int TextureResource::GetChannels() const
{
	return m_image.IsValid() ? m_image->GetChannels() : 0;
}
