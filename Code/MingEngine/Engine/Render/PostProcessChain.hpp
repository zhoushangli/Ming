#pragma once

#include "MingEngine/Core/Math/IntVec2.hpp"
#include "MingEngine/Scene/Resource/ShaderResource.hpp"

#include <map>
#include <string>
#include <vector>

struct TextureData;
class Projection;
class RenderBackend;

struct OutputTextureRef
{
public:
	OutputTextureRef(std::string const& name) : m_name(name) {};

	bool IsValid() const { return m_name != "Undefined"; }

public:
	std::string m_name = "Undefined";
};

struct InputTextureRef
{
public:
	InputTextureRef(std::string const& name, int slot) : m_name(name), m_slot(slot) {};

	bool IsValid() const { return m_name != "Undefined" && m_slot != -1; }

public:
	std::string m_name = "Undefined";
	int         m_slot = -1;
};

class PostProcessPass
{
public:
	PostProcessPass(std::string const& passName, VirtualPath const& postProcessShaderVirtualPath);
	PostProcessPass(std::string const& passName, Ref<ShaderResource> const& shader);
	~PostProcessPass();

	bool HasCustomOutput() const;
	bool HasCustomInputs() const;

public:
	bool m_isEnabled = true;

	std::string         m_name = "Undefined";
	std::wstring        m_wideName; // For use in debug annotations
	Ref<ShaderResource> m_postProcessShaderResource;

	OutputTextureRef             m_customOutput = OutputTextureRef("Undefined");
	std::vector<InputTextureRef> m_customInputs;
};

struct PostProcessContext
{
	Projection const* m_camera;
	RID       m_sceneColor;
	RID       m_sceneDepth;
	RID       m_sceneNormal;
	RID       m_ping;
	RID       m_pong;
	IntVec2           m_outputResolution;
};

class PostProcessChain
{
public:
	PostProcessChain();
	~PostProcessChain();

	void        AddPass(PostProcessPass const& pass);
	RID Render(RenderBackend& renderer, PostProcessContext const& context);

	void        RegisterCustomTexture(std::string const& name, RID texture);
	RID GetCustomTexture(std::string const& name) const;

private:
	std::vector<PostProcessPass>       m_passes;
	std::map<std::string, RID> m_customTextures;
};
