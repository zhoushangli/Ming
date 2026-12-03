#include "MingEngine/Scene/Core/CanvasItem.hpp"

#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"
#include "MingEngine/Scene/Core/CanvasLayer.hpp"
#include "MingEngine/Scene/Core/Viewport.hpp"
#include "MingEngine/Scene/Core/SceneTree.hpp"

CanvasItem::CanvasItem()
{
	m_canvasItemRID = g_engine->m_renderServer->CanvasItemCreate();
}

CanvasItem::~CanvasItem()
{
	g_engine->m_renderServer->CanvasItemFree(m_canvasItemRID);
}

void CanvasItem::SetCanvasClip(bool enabled, Vector2 const& size)
{
	g_engine->m_renderServer->CanvasItemSetClip(m_canvasItemRID, enabled, size);
}

CanvasItem* CanvasItem::GetParentItem() const
{
	for (Node* ancestor = GetParent(); ancestor != nullptr && ancestor != m_data.m_viewport;
		 ancestor       = ancestor->GetParent())
	{
		if (CanvasItem* item = dynamic_cast<CanvasItem*>(ancestor))
		{
			return item;
		}

		if (dynamic_cast<CanvasLayer*>(ancestor) != nullptr)
		{
			break;
		}
	}

	return nullptr;
}

Vector2 CanvasItem::GetLocalPosition() const
{
	return Vector2::Zero;
}

Vector2 CanvasItem::GetGlobalPosition() const
{
	CanvasItem* parent = GetParentItem();

	if (parent != nullptr)
	{
		return parent->GetGlobalPosition() + GetLocalPosition();
	}

	return GetLocalPosition();
}

void CanvasItem::SetVisible(bool visible, bool cancelDrag)
{
	if (m_visible == visible)
	{
		return;
	}

	m_visible = visible;
	g_engine->m_renderServer->CanvasItemSetVisible(m_canvasItemRID, visible);

	if (!visible && GetViewport() != nullptr)
	{
		ObjectID const id = GetObjectID();
		GetViewport()->CancelGuiInteraction(this, true, cancelDrag);

		if (ObjectDatabase::GetInstance<CanvasItem>(id) == nullptr)
		{
			return;
		}
	}

	Notification(Notification_VisibilityChanged);
}

bool CanvasItem::IsVisible() const
{
	return m_visible;
}

bool CanvasItem::IsVisibleInHierarchy() const
{
	if (!m_visible)
	{
		return false;
	}

	CanvasItem* parent = GetParentItem();
	return parent == nullptr || parent->IsVisibleInHierarchy();
}

void CanvasItem::QueueRedraw()
{
	if (m_redrawPending)
	{
		return;
	}

	m_redrawPending = true;
	if (GetSceneTree() != nullptr)
	{
		GetSceneTree()->QueueCanvasRedraw(GetObjectID());
	}
}

void CanvasItem::FlushRedraw()
{
	if (!m_redrawPending)
	{
		return;
	}

	// 1) Allow drawing callbacks to request another redraw for the following frame.
	m_redrawPending = false;
	g_engine->m_renderServer->CanvasItemClear(m_canvasItemRID);
	Notification(Notification_Draw);
}

void CanvasItem::SetMaterial(Ref<MaterialResource> const& material)
{
	ERR_FAIL_COND_MSG(material.IsValid() && dynamic_cast<StandardMaterial2D*>(material.Get()) == nullptr,
		"CanvasItem requires a StandardMaterial2D.");
	m_material = material;
	g_engine->m_renderServer->CanvasItemSetMaterial(m_canvasItemRID, material);
}

void CanvasItem::SetTextureFilter(TextureFilter value)
{
	ERR_FAIL_COND_MSG(value != TextureFilter::Inherit && value != TextureFilter::Nearest && value != TextureFilter::Linear, "Invalid TextureFilter.");
	m_textureFilter = value;
	g_engine->m_renderServer->CanvasItemSetTextureFilter(m_canvasItemRID, value);
}

void CanvasItem::SetTextureRepeat(TextureRepeat value)
{
	ERR_FAIL_COND_MSG(value != TextureRepeat::Inherit && value != TextureRepeat::Disabled && value != TextureRepeat::Enabled, "Invalid TextureRepeat.");
	m_textureRepeat = value;
	g_engine->m_renderServer->CanvasItemSetTextureRepeat(m_canvasItemRID, value);
}

void CanvasItem::SyncPosition()
{
	g_engine->m_renderServer->CanvasItemSetPosition(m_canvasItemRID, GetLocalPosition());
}

void CanvasItem::OnNotification(int notification)
{
	RenderServer* server = g_engine->m_renderServer;
	switch (notification)
	{
	case Notification_EnterTree:
	{
		CanvasItem* parentItem = nullptr;
		m_canvasLayerRID       = RID::Invalid;
		for (Node* ancestor = GetParent(); ancestor != nullptr && ancestor != m_data.m_viewport;
			 ancestor       = ancestor->GetParent())
		{
			if (CanvasItem* item = dynamic_cast<CanvasItem*>(ancestor))
			{
				parentItem       = item;
				m_canvasLayerRID = parentItem->m_canvasLayerRID;
				break;
			}

			if (CanvasLayer* layer = dynamic_cast<CanvasLayer*>(ancestor))
			{
				m_canvasLayerRID = layer->GetCanvasLayerRID();
				break;
			}
		}

		if (!m_canvasLayerRID.IsValid())
		{
			m_canvasLayerRID = m_data.m_viewport->GetCanvasLayerRID();
		}

		server->CanvasItemSetViewport(m_canvasItemRID, m_data.m_viewport->GetViewportRID());
		if (parentItem != nullptr)
		{
			server->CanvasItemSetParent(m_canvasItemRID, parentItem->m_canvasItemRID);
		}
		else
		{
			server->CanvasLayerAddChild(m_canvasLayerRID, m_canvasItemRID);
		}

		server->CanvasItemSetPosition(m_canvasItemRID, GetLocalPosition());
		server->CanvasItemSetVisible(m_canvasItemRID, m_visible);

		m_redrawPending = false;
		QueueRedraw();

		break;
	}

	case Notification_ExitTree:
		GetSceneTree()->CancelCanvasRedraw(GetObjectID());
		m_redrawPending = true;
		server->CanvasItemSetParent(m_canvasItemRID, RID::Invalid);
		server->CanvasItemSetViewport(m_canvasItemRID, RID::Invalid);

		if (m_canvasLayerRID.IsValid())
		{
			server->CanvasLayerRemoveChild(m_canvasLayerRID, m_canvasItemRID);
			m_canvasLayerRID = RID::Invalid;
		}

		break;
	}
}

void CanvasItem::DrawRect(AABB2 const& rect, Color const& color)
{
	if (rect.GetWidth() <= 0.0f || rect.GetHeight() <= 0.0f)
	{
		return;
	}

	g_engine->m_renderServer->CanvasItemAddRect(m_canvasItemRID, rect, color);
}

void CanvasItem::SetChildrenClip(bool enabled, Vector2 const& size)
{
	g_engine->m_renderServer->CanvasItemSetChildrenClip(m_canvasItemRID, enabled, size);
}

void CanvasItem::DrawTriangles(std::vector<Vertex> const& vertices)
{
	g_engine->m_renderServer->CanvasItemAddTriangles(m_canvasItemRID, vertices);
}

void CanvasItem::DrawTriangles(std::vector<Vertex> const& vertices, std::vector<unsigned int> const& indices,
	Ref<TextureResource> const& texture)
{
	g_engine->m_renderServer->CanvasItemAddTriangles(m_canvasItemRID, vertices, indices, texture);
}

void CanvasItem::DrawViewportRect(RID viewport, Rect2 const& rect)
{
	g_engine->m_renderServer->CanvasItemAddViewportRect(m_canvasItemRID, viewport, rect);
}

void CanvasItem::DrawTextureRect(
	Ref<TextureResource> const& texture, Rect2 const& rect, bool isTiling, Color const& color)
{
	if (!texture.IsValid())
	{
		return;
	}

	g_engine->m_renderServer->CanvasItemAddTextureRect(m_canvasItemRID, texture->GetTextureRID(), rect, isTiling, color);
}

void CanvasItem::DrawTextureRectRegion(
	Ref<TextureResource> const& texture, Rect2 const& rect, Rect2 const& sourceRect, Color const& color)
{
	if (!texture.IsValid())
	{
		return;
	}

	g_engine->m_renderServer->CanvasItemAddTextureRectRegion(m_canvasItemRID, texture->GetTextureRID(), rect, sourceRect, color);
}

void CanvasItem::BindMethods()
{
	ClassDatabase::BindMethod("SetVisible", &CanvasItem::SetVisible, { "visible", "cancelDrag" });
	ClassDatabase::BindMethod("IsVisible", &CanvasItem::IsVisible, {});
	ClassDatabase::BindMethod("SetVisibility", &CanvasItem::SetVisibility, { "visible" });
	ClassDatabase::BindMethod("IsVisibleInHierarchy", &CanvasItem::IsVisibleInHierarchy, {});
	ADD_GROUP("Visibility");
	ADD_PROPERTY(
		PropertyInfo(Variant::Type::Bool, "visible", PropertyInfo::Hint::None, "", PropertyInfo::UsageFlags::Default),
		"SetVisibility",
		"IsVisible");

	ClassDatabase::BindMethod("SetMaterial", &CanvasItem::SetMaterial, { "material" });
	ClassDatabase::BindMethod("GetMaterial", &CanvasItem::GetMaterial, {});
	ClassDatabase::BindMethod("SetTextureFilter", &CanvasItem::SetTextureFilter, { "value" });
	ClassDatabase::BindMethod("GetTextureFilter", &CanvasItem::GetTextureFilter, {});
	ClassDatabase::BindMethod("SetTextureRepeat", &CanvasItem::SetTextureRepeat, { "value" });
	ClassDatabase::BindMethod("GetTextureRepeat", &CanvasItem::GetTextureRepeat, {});
	ADD_GROUP("Sampling", "texture_");
	ADD_PROPERTY(PropertyInfo(Variant::Type::Int, "texture_filter", PropertyInfo::Hint::Enum, "Inherit:0,Nearest:1,Linear:2", PropertyInfo::UsageFlags::Default), "SetTextureFilter", "GetTextureFilter");
	ADD_PROPERTY(PropertyInfo(Variant::Type::Int, "texture_repeat", PropertyInfo::Hint::Enum, "Inherit:0,Disabled:1,Enabled:2", PropertyInfo::UsageFlags::Default), "SetTextureRepeat", "GetTextureRepeat");
	ADD_GROUP("Material");
	ADD_PROPERTY(PropertyInfo(Variant::Type::ObjectPtr, "material", PropertyInfo::Hint::ResourceType,
		"StandardMaterial2D", PropertyInfo::UsageFlags::Default), "SetMaterial", "GetMaterial");
}
