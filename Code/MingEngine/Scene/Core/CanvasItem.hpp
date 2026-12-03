#pragma once

#include "MingEngine/Core/Math/AABB2.hpp"
#include "MingEngine/Core/Math/Rect2.hpp"
#include "MingEngine/Core/Render/RID.hpp"
#include "MingEngine/Core/Render/Vertex.hpp"
#include "MingEngine/Engine/Render/RenderTypes.hpp"
#include "MingEngine/Scene/Resource/StandardMaterial2D.hpp"
#include "MingEngine/Scene/Core/Node.hpp"

#include <vector>

class RenderServer;

// Canvas Item is the render side entry for 2d rendering functions, like 2d nodes or ui nodes
// Basically, canvas item will register itself to the render server
// and provide vairous drawing functions to the render server
class CanvasItem : public Node
{
	MCLASS(CanvasItem, Node);
	friend class SceneTree;

public:
	enum
	{
		Notification_Draw              = 30,
		Notification_VisibilityChanged = 33
	};

public:
	CanvasItem();
	~CanvasItem() override;

	CanvasItem*     GetParentItem() const;
	virtual Vector2 GetLocalPosition() const;
	Vector2         GetGlobalPosition() const;

	void SetVisible(bool visible, bool cancelDrag = true);
	void SetVisibility(bool visible) { SetVisible(visible); }
	bool IsVisible() const;
	bool IsVisibleInHierarchy() const;

	void SetMaterial(Ref<MaterialResource> const& material);
	Ref<MaterialResource> GetMaterial() const { return m_material; }

	void SetTextureFilter(TextureFilter value);
	TextureFilter GetTextureFilter() const { return m_textureFilter; }
	void SetTextureRepeat(TextureRepeat value);
	TextureRepeat GetTextureRepeat() const { return m_textureRepeat; }

	void QueueRedraw();
	void SetCanvasClip(bool enabled, Vector2 const& size);
	void SetChildrenClip(bool enabled, Vector2 const& size);

protected:
	static void BindMethods();

	// ATTENTION!
	// All the rect here are in local space, not global space.
	// We do this because we a CanvasItem drawing
	// he just need to care about what he looks like in his own local space, not the global space.
	void DrawRect(AABB2 const& rect, Color const& color);
	void DrawTriangles(std::vector<Vertex> const& vertices);
	void DrawTriangles(std::vector<Vertex> const& vertices, std::vector<unsigned int> const& indices,
		Ref<TextureResource> const& texture = {});
	void DrawTextureRect(
		Ref<TextureResource> const& texture,
		Rect2 const&                rect,
		bool                        isTiling = false,
		Color const&                color    = Color::White);
	void DrawViewportRect(RID viewport, Rect2 const& rect);
	void DrawTextureRectRegion(
		Ref<TextureResource> const& texture,
		Rect2 const&                rect,
		Rect2 const&                sourceRect,
		Color const&                color = Color::White);

	void SyncPosition();

	void OnNotification(int notification);

private:
	void FlushRedraw();

private:
	bool m_visible       = true;
	bool m_redrawPending = true;

	Ref<MaterialResource> m_material;

	TextureFilter m_textureFilter = TextureFilter::Inherit;
	TextureRepeat m_textureRepeat = TextureRepeat::Inherit;

	RID m_canvasItemRID  = RID::Invalid;
	RID m_canvasLayerRID = RID::Invalid;
};
