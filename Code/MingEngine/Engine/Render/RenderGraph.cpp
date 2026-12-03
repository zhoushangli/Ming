#include "MingEngine/Engine/Render/RenderGraph.hpp"

void RenderGraph::Reset()
{
	m_passes.clear();
	m_projection = Projection();
}

void RenderGraph::SetProjection(Projection const& projection)
{
	m_projection = projection;
}

RenderGraph::RasterPass& RenderGraph::AddRasterPass(char const* name)
{
	RasterPass& pass = m_passes.emplace_back();
	pass.m_name = name != nullptr ? name : "";
	pass.m_projection = m_projection;
	return pass;
}

RenderGraph::RasterPass& RenderGraph::AddFullscreenPass(char const* name)
{
	RasterPass& pass = AddRasterPass(name);
	pass.m_projection = Projection();
	return pass;
}

void RenderGraph::RasterPass::SetColorAttachment(unsigned int slot, RID texture, std::optional<Color> clearColor)
{
	if (slot >= m_colors.size())
	{
		m_invalidAttachments = true;
		return;
	}

	m_colors[slot] = {texture, clearColor};
}

void RenderGraph::RasterPass::SetDepthAttachment(RID texture, bool clear, bool readOnly)
{
	m_depth = texture;
	m_clearDepth = clear;
	m_depthReadOnly = readOnly;
}

void RenderGraph::RasterPass::SetBackBufferAttachment(IntVec2 resolution)
{
	m_backBuffer = true;
	m_backBufferResolution = resolution;
}

void RenderGraph::RasterPass::SetViewport(IntVec2 resolution, IntVec2 topLeft)
{
	m_resolution = resolution;
	m_topLeft = topLeft;
	m_customViewport = true;
}

void RenderGraph::RasterPass::SetProjection(Projection projection)
{
	m_projection = projection;
}

void RenderGraph::RasterPass::SetTextureInput(unsigned int slot, RID texture)
{
	for (auto& input : m_inputs)
	{
		if (input.m_slot == slot)
		{
			input.m_texture = texture;
			return;
		}
	}

	m_inputs.push_back({slot, texture, SamplerMode::POINT_CLAMP});
}

void RenderGraph::RasterPass::DrawRequests(std::vector<RenderRequest> const& requests, RID shaderOverride)
{
	DrawCommand& command = m_draws.emplace_back();
	command.m_type = DrawCommandType::Requests;
	command.m_requests = requests;
	command.m_shader = shaderOverride;
}

void RenderGraph::RasterPass::DrawFullscreen(RID shader, std::vector<MaterialTextureBinding> const& inputs)
{
	DrawCommand& command = m_draws.emplace_back();
	command.m_type = DrawCommandType::Fullscreen;
	command.m_shader = shader;
	command.m_inputs = inputs;
}

bool RenderGraph::RasterPass::UsesAttachment(RID texture) const
{
	return texture.IsValid() && (texture == m_colors[0].m_texture
		|| texture == m_colors[1].m_texture || texture == m_depth);
}
