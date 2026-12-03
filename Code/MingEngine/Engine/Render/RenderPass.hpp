#pragma once

class RenderGraph;
struct RenderFrameData;

class RenderPass
{
public:
	virtual ~RenderPass() = default;

	virtual void Record(RenderGraph* graph, RenderFrameData const* frame) = 0;
};
