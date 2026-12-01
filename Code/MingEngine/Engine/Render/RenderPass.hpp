#pragma once

class RenderServer;
class RenderBackend;
struct ViewportData;

struct RenderPassContext
{
	RenderServer& m_server;
	RenderBackend& m_backend;
	ViewportData const* m_viewport;
};

class RenderPass
{
public:
	virtual ~RenderPass() = default;

	virtual void Execute(RenderPassContext& context) = 0;
};
