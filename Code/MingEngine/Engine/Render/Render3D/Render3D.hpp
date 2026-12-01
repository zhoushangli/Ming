#pragma once

#include <vector>

class RenderServer;
class RenderBackend;
class RenderPass;
class Projection;
struct ViewportData;
struct CameraData;

class Render3D
{
public:
	Render3D(RenderServer& server, RenderBackend& backend);
	~Render3D();

	Render3D(Render3D const&)            = delete;
	Render3D& operator=(Render3D const&) = delete;

	void Render(ViewportData* viewport, CameraData const& camera);
	void RenderOverlay(ViewportData const* viewport, CameraData const& camera);

private:
	// void RenderPostProcess(ViewportData* viewport, Projection const& projection);

private:
	RenderServer&  m_server;
	RenderBackend& m_backend;

	std::vector<RenderPass*> m_passes;
};
