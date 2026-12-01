#pragma once

class RenderServer;
class RenderBackend;
class Projection;
struct ViewportData;
struct CameraData;

class Render2D
{
public:
	Render2D(RenderServer& server, RenderBackend& backend);
	void Render(ViewportData const* viewport);

private:
	RenderServer&  m_server;
	RenderBackend& m_backend;
};
