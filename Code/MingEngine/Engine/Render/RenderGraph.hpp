#pragma once

#include "MingEngine/Engine/Render/RenderContext.hpp"

#include <deque>
#include <optional>
#include <vector>

class RenderServer;

class RenderGraph
{
	friend class RenderServer;

public:
	struct ColorAttachment
	{
		RID m_texture = RID::Invalid;
		std::optional<Color> m_clearColor;
	};

	enum class DrawCommandType
	{
		Requests,
		Fullscreen,
	};

	struct DrawCommand
	{
		DrawCommandType m_type = DrawCommandType::Requests;
		std::vector<RenderRequest> m_requests;
		RID m_shader = RID::Invalid;
		std::vector<MaterialTextureBinding> m_inputs;
	};

	class RasterPass
	{
		friend class RenderGraph;
		friend class RenderServer;

	public:
		void SetColorAttachment(unsigned int slot, RID texture, std::optional<Color> clearColor = {});
		void SetDepthAttachment(RID texture, bool clear = false, bool readOnly = false);
		void SetBackBufferAttachment(IntVec2 resolution);
		void SetViewport(IntVec2 resolution, IntVec2 topLeft = IntVec2::Zero);
		void SetProjection(Projection projection);
		void SetTextureInput(unsigned int slot, RID texture);

		void DrawRequests(std::vector<RenderRequest> const& requests, RID shaderOverride = RID::Invalid);
		void DrawFullscreen(RID shader, std::vector<MaterialTextureBinding> const& inputs);

	private:
		bool UsesAttachment(RID texture) const;

	private:
		std::string m_name;
		std::array<ColorAttachment, 2> m_colors;
		RID m_depth = RID::Invalid;
		bool m_clearDepth = false;
		bool m_depthReadOnly = false;
		bool m_backBuffer = false;
		bool m_invalidAttachments = false;
		// Always hold a projection; fullscreen and clear passes use the identity default without requiring a camera.
		// e.g. AddFullscreenPass() resets this value instead of representing an absent projection.
		Projection m_projection;
		IntVec2 m_backBufferResolution = IntVec2::Zero;
		IntVec2 m_resolution = IntVec2::Zero;
		IntVec2 m_topLeft = IntVec2::Zero;
		bool m_customViewport = false;
		std::vector<DrawCommand> m_draws;
		std::vector<MaterialTextureBinding> m_inputs;
	};

public:
	void Reset();
	void SetProjection(Projection const& projection);

	RasterPass& AddRasterPass(char const* name);
	RasterPass& AddFullscreenPass(char const* name);

private:
	// Default to identity before SetProjection(); geometry recording must supply the intended view.
	// e.g. Reset() discards the previous pipeline view, and AddRasterPass() copies this value.
	Projection m_projection;
	std::deque<RasterPass> m_passes;
};
