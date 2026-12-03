#include "MingEngine/Scene/Resource/StandardMaterial2D.hpp"
#include "MingEngine/Scene/Resource/StandardMaterial3D.hpp"
#include "MingEngine/Core/Object/ClassDatabase.hpp"
#define NOMINMAX
#include "MingEngine/Engine/Application/App.hpp"
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/SpriteSheet.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"
#include "MingEngine/Engine/Render/RenderBackend.hpp"
#include "MingEngine/Engine/Render/RenderGraph.hpp"
#include "MingEngine/Engine/Render/RenderPipeline.hpp"
#include "MingEngine/Engine/Render/RenderFeature.hpp"
#include "MingEngine/Engine/Render/BuiltinShaders.hpp"
#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Editor/Gizmos/GizmosShapes.hpp"
#include "MingEngine/Engine/Render/TextServer.hpp"
#include "MingEngine/Scene/Resource/FontResource.hpp"
#include "MingEngine/Core/IO/ResourceLoader.hpp"
#include "MingEngine/Scene/Core/SceneTree.hpp"
#include "MingEngine/Scene/Core/Viewport.hpp"
#include "MingEngine/Scene/3D/Camera3D.hpp"
#include "MingEngine/Scene/3D/Light3D.hpp"
#include "MingEngine/Scene/3D/MeshInstance3D.hpp"
#include "MingEngine/Scene/Physics/CapsuleCollider3D.hpp"
#include "MingEngine/Scene/Physics/CylinderZCollider3D.hpp"
#include "MingEngine/Scene/GUI/Label.hpp"
#include "MingEngine/Scene/GUI/TextureRect.hpp"
#include "MingEngine/Core/IO/Image.hpp"
#include "MingEngine/Scene/Resource/ShaderMaterial.hpp"
#include "MingEngine/Scene/Resource/SurfaceTool.hpp"
#include "MingEngine/Core/Render/VertexUtils.hpp"
#include "ThirdParty/GLFW/glfw3.h"
#include <d3d11.h>
#include <wrl/client.h>
#undef OPAQUE
#undef RegisterClass
#undef GetClassName
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cmath>
#include <stdexcept>
#include "MingEngine/Core/Object/Callable.hpp"

namespace
{
class ShaderChangeProbe : public RefCounted
{
	MCLASS(ShaderChangeProbe, RefCounted)

public:
	void OnChanged() { ++m_changes; }

protected:
	static void BindMethods()
	{
		ClassDatabase::BindMethod("OnChanged", &ShaderChangeProbe::OnChanged, {});
	}

public:
	int m_changes = 0;
};

class CanvasRedrawProbe : public CanvasItem
{
	MCLASS(CanvasRedrawProbe, CanvasItem)

public:
	void LeaveTree() { MoveToSceneTree(nullptr); }
	void EnterTree(SceneTree* tree) { MoveToSceneTree(tree); }

protected:
	void OnNotification(int notification)
	{
		switch (notification)
		{
		case Notification_Draw:
			++draws;
			drawnColor = color;
			DrawRect(AABB2(Vector2::Zero, Vector2(8, 8)), color);
			if (requestAgain)
			{
				requestAgain = false;
				QueueRedraw();
			}
			break;
		}
	}

public:
	int draws = 0;
	Color color = Color::Red;
	Color drawnColor = Color::White;
	bool requestAgain = false;
};

class UpdatingMaterial : public ShaderMaterial
{
protected:
	void PrepareShader() override
	{
		if (m_target.IsValid())
		{
			m_target->SetShaderParameter("rgb", Vector3(0.f, 0.f, 1.f));
			m_target = nullptr;
		}
	}

public:
	Ref<ShaderMaterial> m_target;
};

Ref<UpdatingMaterial> updatingMaterial;
std::vector<Ref<ShaderMaterial>> parameterMaterials;
std::vector<Label*> meshLabels;
std::vector<Label*> materialLabels;
std::vector<TextureRect*> canvasSamples;
MeshInstance3D* standardPreview = nullptr;
MeshInstance3D* texturePreview = nullptr;

void UpdatePreviewLayout(App& app)
{
	float height = static_cast<float>(app.GetEngine()->m_windowSystem->GetClientDimensions().y);
	for (size_t index = 0; index < meshLabels.size(); ++index)
	{
		meshLabels[index]->SetPosition(Vector2((2.f + (index % 3) * 3.f) * height / 8.f - 190.f,
			(1.f - (index < 3 ? 3.f : 6.f) / 8.f) * height + height * 0.75f / 8.f));
	}
	for (size_t index = 0; index < materialLabels.size(); ++index)
	{
		materialLabels[index]->SetPosition(Vector2(32.f + index * 220.f, height - 132.f));
	}
	for (size_t index = 0; index < canvasSamples.size(); ++index)
	{
		canvasSamples[index]->SetPosition(Vector2(32.f + index * 220.f, height - 100.f));
	}
	if (standardPreview != nullptr && height > 0.f)
	{
		standardPreview->SetLocalPosition(Vector3(772.f * 8.f / height, 60.f * 8.f / height, 0.f));
	}
	if (texturePreview != nullptr && height > 0.f)
	{
		texturePreview->SetLocalPosition(Vector3(992.f * 8.f / height, 60.f * 8.f / height, 0.f));
	}
}


void Check(bool passed, char const* message)
{
	if (!passed)
	{
		throw std::runtime_error(message);
	}
}

void VerifyParsing()
{
	MShaderParseResult result;
	std::string error;
	auto parse = [&](std::string const& source)
	{
		return MShaderParser::Parse(source, "Case.mshader", result, error);
	};
	Check(parse("shader_type spatial;"), "shader type alone is valid");
	Check(!result.m_hasVertex && !result.m_hasFragment && result.m_uniforms.empty(), "both callbacks may be omitted");
	Check(parse("shader_type spatial; uniform Texture2D albedo;"), "texture-only uniform source parses");
	Check(result.m_uniformSource == "Texture2D albedo : register(t3);\n"
		&& result.m_uniforms[0].m_defaultValue.GetType() == Variant::Type::ObjectPtr
		&& result.m_uniforms[0].m_defaultValue.As<Object*>() == nullptr
		&& result.m_uniforms[0].m_hint == PropertyInfo::Hint::ResourceType
		&& result.m_uniforms[0].m_hintData == "TextureResource", "texture metadata exposes a nullable resource without a constant buffer");
	Check(parse("shader_type spatial; group_uniforms Maps; uniform Texture2D a; uniform float x; uniform Texture2D b; uniform float4 y;"), "mixed texture and numeric uniforms parse");
	Check(result.m_uniforms[0].m_textureSlot == 3 && result.m_uniforms[2].m_textureSlot == 4
		&& result.m_uniforms[1].m_offset == 0 && result.m_uniforms[3].m_offset == 16
		&& result.m_uniforms[2].m_group == "Maps", "texture slots, numeric offsets and groups stay independent");
	std::string textures = "shader_type spatial;";
	for (int i = 0; i < 13; ++i)
	{
		textures += "\nuniform Texture2D map" + std::to_string(i) + ";";
	}
	Check(parse(textures) && result.m_uniforms.back().m_textureSlot == 15, "last available texture slot is accepted");
	Check(!parse(textures + "\nuniform Texture2D overflow;") && error.find("Case.mshader:15:") == 0, "texture capacity overflow reports its source line");
	for (char const* invalid : { "uniform Texture2D x = 0;", "uniform Texture2D x[2];",
		"uniform Texture2D x : hint_color;", "uniform Texture2D x, y;", "uniform Texture2D x; uniform float x;" })
	{
		Check(!parse(std::string("shader_type spatial; ") + invalid) && !error.empty() && result.m_uniforms.empty(), "invalid texture declarations fail with diagnostics");
	}
	Check(parse("\xEF\xBB\xBF// uniform fake {\nshader_type spatial;\nuniform float a = -1.25e-2;\nuniform float2 b = float2(+1, 2.f);\nuniform float3 c;\nuniform float4 d = float4(1,2,3,4);\nstruct Extra { float x; };\nfloat helper(float x) { if (x > 0) { return x; } return 0; }\nvoid vertex(inout VertexContext arbitrary) { arbitrary.modelPosition.x += helper(a); }"), "top level parser preserves ordinary HLSL");
	Check(result.m_hasVertex && !result.m_hasFragment && result.m_uniforms.size() == 4, "callbacks and uniform declarations recognized");
	Check(std::abs(result.m_uniforms[0].m_defaultValue.As<float>() + 0.0125f) < 0.00001f, "signed exponent default");
	Check(result.m_uniforms[1].m_defaultValue.As<Vector2>() == Vector2(1.f, 2.f), "vector default");
	Check(result.m_uniforms[2].m_defaultValue.As<Vector3>() == Vector3::Zero, "implicit zero vector");
	Check(parse("shader_type spatial;\ngroup_uniforms Appearance;\nuniform float opacity : hint_range(0,1) = 0.8;\nuniform float4 tint : hint_color = float4(0.12345,0.5,0.8,1);\ngroup_uniforms Effect;\nuniform int mode : hint_enum(\"Normal\",\"Glow\") = 1;\nuniform int count : hint_range(-10,10,2) = -10;\ngroup_uniforms;\nuniform int limit = -2147483648;\nuniform int maximum = 2147483647;"), "all uniform hints and group syntax parse");
	Check(result.m_uniforms[0].m_hint == PropertyInfo::Hint::Range && result.m_uniforms[0].m_hintData == "0,1,0.001", "float range gets a default step");
	Check(result.m_uniforms[1].m_defaultValue.As<Color>().r == 0.12345f && result.m_uniforms[1].m_hint == PropertyInfo::Hint::Color, "color uses float Color without losing precision");
	Check(result.m_uniforms[2].m_hintData == "Normal:0,Glow:1" && result.m_uniforms[2].m_defaultValue.As<int>() == 1, "enum retains labels and integer value");
	Check(result.m_uniforms[0].m_group == "Appearance" && result.m_uniforms[2].m_group == "Effect" && result.m_uniforms[4].m_group.empty(), "group changes and termination do not rename parameters");
	Check(result.m_uniforms[1].m_byteSize == 16 && result.m_uniforms[2].m_byteSize == 4 && result.m_uniforms[2].m_offset == 32, "payload bytes remain distinct from padded slots");
	Check(result.m_uniformSource.find("int mode : packoffset(c2)") != std::string::npos, "integer stays an HLSL integer");
	Check(!parse("shader_type spatial;\ngroup_uniforms A;\nuniform int count = 2147483648;") && error.find("Case.mshader:3:") == 0, "integer overflow reports original source line");
	for (char const* invalid : {
		"uniform int x = -2147483649;", "uniform int x = 1.0;", "uniform int x = 1e2;",
		"uniform float x : hint_color;", "uniform float4 x : hint_range(0,1);",
		"uniform float x : hint_enum(\"A\");", "uniform int x : hint_enum();", "uniform int x : hint_enum(\"\");",
		"uniform float x : hint_range(1,0);", "uniform float x : hint_range(0,1,0);",
		"uniform float x : hint_range(0,1,-1);", "uniform int x : hint_range(0,1,0.1);",
		"uniform float x : unknown;", "uniform float4 x : hint_color, hint_color;",
		"uniform float4 x : hint_color : hint_color;", "group_uniforms A.B;",
		"group_uniforms", "uniform float x :", "uniform float x : hint_range(0,",
		"uniform int x : hint_enum(\"A\",", "void helper() {} group_uniforms A;" })
	{
		Check(!parse(std::string("shader_type spatial; ") + invalid), "invalid hint, integer or group rejected");
		Check(result.m_uniforms.empty() && !error.empty(), "parse failures clear partial declarations");
	}
	for (char const* invalid : {
		"", "shader_type canvas_item;", "shader_type spatial; shader_type spatial;",
		"shader_type spatial; uniform bool x;", "shader_type spatial; uniform float x; uniform float x;",
		"shader_type spatial; uniform float x = 1 + 2;", "shader_type spatial; uniform float2 x = float2(1);",
		"shader_type spatial; uniform float x[2];", "shader_type spatial; uniform float x, y;",
		"shader_type spatial; void vertex(VertexContext v) {}", "shader_type spatial; void vertex(inout FragmentContext v) {}",
		"shader_type spatial; void vertex(inout VertexContext v);", "shader_type spatial; void vertex(inout VertexContext v) {} void vertex(inout VertexContext v) {}",
		"shader_type spatial; void helper() {} uniform float x;", "shader_type spatial; void helper() { (]; }",
		"shader_type spatial; /* unfinished", "shader_type spatial; void fragment(inout FragmentContext f) {" })
	{
		Check(!parse(invalid) && error.find("Case.mshader:") == 0, "invalid source rejected with source location");
	}
	Check(parse("#define SCALE 2\nshader_type spatial;\nuniform float x;\nvoid fragment(inout FragmentContext f) { f.color *= SCALE; }"), "preprocessor directive passes through");
	Check(result.m_source.find("#define SCALE 2") != std::string::npos, "directive source preserved");
	Check(parse("#define SCALE \\\n 2\nshader_type spatial;"), "multiline directive ignored by declaration scan");
	std::string large = "shader_type spatial;";
	for (int i = 0; i < 4096; ++i)
	{
		large += "uniform float p" + std::to_string(i) + ";";
	}
	Check(parse(large), "maximum supported constant buffer accepted");
	Check(parse(large + "uniform Texture2D albedo;"), "texture does not consume constant buffer capacity");
	Check(!parse(large + "uniform float overflow;"), "oversized constant buffer rejected");

	Check(parse("shader_type spatial; uniform float value = 2.0; uniform float2 offset;"), "material metadata source");
	auto shader = CreateRef<ShaderResource>();
	shader->SetUniforms(result.m_uniforms);
	auto material = CreateRef<ShaderMaterial>();
	material->SetShaderResource(shader);
	Check(material->GetShaderParameter("value").As<float>() == 2.f, "material starts with shader defaults");
	Check(material->SetShaderParameter("value", 3.f), "valid material parameter");
	Check(!material->SetShaderParameter("value", 3), "strict parameter type");
	Check(!material->SetShaderParameter("unknown", 3.f), "unknown parameter rejected");
	Check(material->GetShaderParameter("value").As<float>() == 3.f, "rejected setter preserves value");
	Check(material->SetShaderParameter("value", 3.f), "same value accepted");
	auto replacement = CreateRef<ShaderResource>();
	replacement->SetUniforms(result.m_uniforms);
	material->SetShaderResource(replacement);
	material->SetShaderResource(shader);
	Check(material->GetShaderParameter("value").As<float>() == 3.f, "shader replacement preserves matching values");
	Check(material->SetShaderParameter("value", 4.f), "set before reload");
	auto reloaded = CreateRef<ShaderResource>();
	result.m_uniforms[0].m_defaultValue = Variant(5.f);
	reloaded->SetUniforms(result.m_uniforms);
	Check(shader->MoveFrom(std::move(*reloaded)), "reload shader metadata");
	Check(material->GetShaderParameter("value").As<float>() == 4.f, "resource change preserves matching values");

	ClassDatabase::RegisterClass<ShaderChangeProbe>();
	auto resourceEvents = CreateRef<ShaderChangeProbe>();
	auto materialEvents = CreateRef<ShaderChangeProbe>();
	shader->Connect("changed", Callable(resourceEvents.Get(), "OnChanged"));
	material->Connect("property_list_changed", Callable(materialEvents.Get(), "OnChanged"));
	shader->SetUniforms(result.m_uniforms);
	Check(resourceEvents->m_changes == 1 && materialEvents->m_changes == 1,
		"shader change emits resource and material property-list notifications");
	auto notifiedReload = CreateRef<ShaderResource>();
	notifiedReload->SetUniforms(result.m_uniforms);
	Check(shader->MoveFrom(std::move(*notifiedReload)) && resourceEvents->m_changes == 2
		&& materialEvents->m_changes == 2, "reload emits one notification after replacing complete shader data");
	Check(!shader->MoveFrom(std::move(*material)) && resourceEvents->m_changes == 2,
		"rejected shader replacement emits no change notification");
	auto detached = CreateRef<ShaderResource>();
	detached->SetUniforms(result.m_uniforms);
	material->SetShaderResource(detached);
	int changes = materialEvents->m_changes;
	shader->SetUniforms(result.m_uniforms);
	Check(materialEvents->m_changes == changes, "replaced shader no longer notifies the material");
	material->SetShaderResource(shader);
	auto subscriber = CreateRef<ShaderMaterial>();
	subscriber->SetShaderResource(shader);
	Callable subscription(subscriber.Get(), "OnShaderChanged");
	Check(shader->IsConnected("changed", subscription), "material subscribes to shared shader");
	subscriber = nullptr;
	Check(!shader->IsConnected("changed", subscription), "destroyed material disconnects from shader");

	Check(ClassDatabase::GetConstructor("MaterialResource") == nullptr, "base material cannot be constructed through reflection");
	auto standard2D = CreateRef<StandardMaterial2D>();
	auto standard3D = CreateRef<StandardMaterial3D>();
	Check(!standard2D->HasMethod("SetDepthMode") && !standard2D->HasMethod("SetDiffuseTexture")
		&& !standard2D->HasMethod("SetShaderResource"), "2D API excludes 3D and shader replacement properties");
	Check(standard3D->HasMethod("SetNormalTexture") && !standard3D->HasMethod("SetShaderParameter")
		&& !standard3D->HasMethod("SetShaderResource"), "3D exposes only its fixed contract");
	Check(!material->HasMethod("SetTint") && material->HasMethod("SetShaderParameter"), "custom material has no standard surface API");
	standard2D->SetTint(Color::Blue);
	Check(standard2D->GetTint() == Color::Blue && standard3D->GetTint() == Color::White, "independent standard parameter caches");
	auto texture = CreateRef<TextureResource>();
	standard3D->SetDiffuseTexture(texture);
	auto standardCopy = CreateRef<StandardMaterial3D>();
	Check(standardCopy->MoveFrom(std::move(*standard3D)) && standardCopy->GetDiffuseTexture() == texture,
		"resource copy retains texture ownership and values");
	standardCopy->SetTint(Color::Red);
	Check(standard3D->GetTint() == Color::White, "copy uses an independent cache");
	Check(!standardCopy->MoveFrom(std::move(*standard2D)), "resource copy rejects another concrete material type");

	auto copied = CreateRef<ShaderMaterial>();
	Check(copied->MoveFrom(std::move(*material)) && copied->GetShaderParameter("value").As<float>() == 4.f,
		"custom material copy preserves parameter overrides");
	copied->SetShaderParameter("value", 7.f);
	Check(material->GetShaderParameter("value").As<float>() == 4.f, "custom material copies do not share mutable values");
	Check(parse("shader_type spatial; uniform float2 value = float2(1,2); uniform float added = 9;"), "changed schema source");
	shader->SetUniforms(result.m_uniforms);
	Check(material->GetShaderParameter("value").As<Vector2>() == Vector2(1.f, 2.f), "type changes restore new defaults");
	Check(material->GetShaderParameter("added").As<float>() == 9.f, "new uniform uses declaration default");
	Check(material->GetShaderParameter("offset").IsEmpty(), "removed uniform is discarded");
	material->SetShaderResource({});
	Check(material->GetShaderParameter("added").IsEmpty(), "clearing shader clears parameters");
    Check(parse("shader_type spatial;"), "render mode defaults parse");
    Check(result.m_config.m_blendMode == BlendMode::OPAQUE
        && result.m_config.m_depthMode == DepthMode::READ_WRITE_LESS_EQUAL
        && result.m_config.m_rasterizerMode == RasterizerMode::SOLID_CULL_BACK, "default render modes match existing 3D defaults");
    for (auto blend : {"blend_opaque", "blend_alpha", "blend_additive"})
    {
        for (auto depth : {"depth_disabled", "depth_read_only_always", "depth_read_only_less_equal", "depth_read_write_less_equal"})
        {
            for (auto raster : {"solid,cull_back", "solid,cull_disabled", "wireframe,cull_back", "wireframe,cull_disabled"})
            {
                Check(parse(std::string("shader_type spatial; render_mode ") + blend + "," + depth + "," + raster + ";"), "supported render mode combination");
            }
        }
    }
    for (auto invalid : {"render_mode unknown;", "render_mode blend_alpha,blend_opaque;", "render_mode cull_back,cull_back;",
        "render_mode wireframe,solid;", "render_mode depth_disabled,depth_read_only_always;", "render_mode blend_alpha",
        "render_mode cull_back; render_mode wireframe;", "void helper() {} render_mode cull_back;"})
    {
        Check(!parse(std::string("shader_type spatial;\n") + invalid) && error.find(":2:") != std::string::npos,
            "invalid render modes report original source location");
    }
    Check(parse("shader_type spatial; uniform float x; render_mode blend_alpha,cull_disabled,wireframe; void fragment(inout FragmentContext f) {}")
        && result.m_config.m_rasterizerMode == RasterizerMode::WIREFRAME_CULL_NONE
        && result.m_source.find("render_mode") == std::string::npos, "state declaration is erased before HLSL compilation");
	std::printf("MSHADER: PASS parser, defaults, signature validation, limits and material cache\n");
}

void Populate(App& app)
{
	Node* root = app.GetEngine()->m_sceneSystem->GetSceneTree()->GetScene();
	auto* overlay = MemNew<Control>();
	root->AddNode(overlay);
	auto* camera = MemNew<Camera3D>();
	camera->SetOrthogonal(8.f, 0.f, 10.f);
	IntVec2 dimensions = app.GetEngine()->m_windowSystem->GetClientDimensions();
	camera->SetLocalTransform(Matrix4x4(
		Vector3(0, 0, 1), Vector3(-1, 0, 0), Vector3(0, 1, 0),
		Vector3(4.f * dimensions.x / dimensions.y, 4.f, -1.f)));
	root->AddNode(camera);
	auto* sun = MemNew<DirectionalLight3D>();
	sun->SetWorldForward(Vector3(0.f, 0.f, 1.f));
	sun->SetIntensity(0.6f);
	root->AddNode(sun);
	auto makeMesh = [](Color const& color, bool reversed = false)
	{
		auto surface = CreateRef<SurfaceTool>();
		surface->SetColor(color);
		surface->SetNormal(Vector3(0.f, 0.f, -1.f));
		surface->SetTangent(Vector3(1.f, 0.f, 0.f));
		surface->SetBitangent(Vector3(0.f, 1.f, 0.f));
		surface->AddVertex(Vector3(-0.6f, -0.6f, 0.5f));
		surface->AddVertex(Vector3(-0.6f, 0.6f, 0.5f));
		surface->AddVertex(Vector3(0.6f, 0.6f, 0.5f));
		surface->AddVertex(Vector3(0.6f, -0.6f, 0.5f));
		for (uint32_t index : {0, 1, 2, 0, 2, 3})
		{
			surface->AddIndex(reversed ? 3 - index : index);
		}
		return surface->CreateMeshResource();
	};
	auto mesh = makeMesh(Color::White);
	char const* shaders[] = {"res://Empty.mshader", "res://SmallUniforms.mshader", "res://Red.mshader"};
	char const* labels[] = {"Empty callbacks", "Vertex: model Y + 1", "Fragment: red surface"};
	for (int i = 0; i < 6; ++i)
	{
		auto shader = Ref<ShaderResource>(ResourceLoader::Load(i < 3 ? shaders[i] : "res://Uniforms.mshader"));
		Check(shader.IsValid() && app.GetEngine()->m_renderServer->GetShaderData(shader->GetShaderRID()) != nullptr, "load MShader through ResourceLoader");
		if (i >= 4)
		{
			Check(shader == parameterMaterials[0]->GetShaderResource(), "materials share the same cached ShaderResource");
		}
		Ref<ShaderMaterial> material;
		if (i == 5)
		{
			updatingMaterial = CreateRef<UpdatingMaterial>();
			material = updatingMaterial;
		}
		else
		{
			material = CreateRef<ShaderMaterial>();
		}
		material->SetShaderResource(shader);
		if (i >= 3)
		{
			parameterMaterials.push_back(material);
			if (i == 4)
			{
				Check(material->SetShaderParameter("rgb", Vector3(1.f, 0.f, 0.f)), "set independent red material");
				Check(material->SetShaderParameter("mode", -7), "set signed integer shader parameter");
			}
			if (i == 5)
			{
				Check(material->SetShaderParameter("height", 0.5f), "set scalar");
				Check(material->SetShaderParameter("offset", Vector2(0.25f, 0.f)), "set float2");
				Check(material->SetShaderParameter("multiplier", Color(-0.25f, 1.5f, 0.12345f, 0.87654f)), "set extended float Color");
				Check(material->SetShaderParameter("rgb", Vector3(1.f, 1.f, 1.f)), "set float3");
				Check(material->SetShaderParameter("mode", -8), "select extended color verification");
			}
		}
		auto* instance = MemNew<MeshInstance3D>();
		instance->SetMeshResource(i == 5 ? makeMesh(Color(-0.25f, 1.5f, 0.12345f, 0.87654f)) : mesh);
		instance->SetMaterialOverride(material);
		instance->SetLocalPosition(Vector3(2.f + (i % 3) * 3.f, i < 3 ? 3.f : 6.f, 0.f));
		root->AddNode(instance);
		auto* label = MemNew<Label>();
		label->SetText(i < 3 ? labels[i] : i == 3 ? "Uniform default / runtime update" : i == 4 ? "Shared shader: red" : "Float vertex + uniform: blue");
		float const height = static_cast<float>(app.GetEngine()->m_windowSystem->GetClientDimensions().y);
		label->SetPosition(Vector2((2.f + (i % 3) * 3.f) * height / 8.f - 190.f, (1.f - (i < 3 ? 3.f : 6.f) / 8.f) * height + height * 0.75f / 8.f));
		label->SetHorizontalAlignment(HorizontalAlignment::Center);
		label->UpdateSize(Vector2(380.f, 32.f));
		overlay->AddNode(label);
		meshLabels.push_back(label);
	}
	float height = static_cast<float>(app.GetEngine()->m_windowSystem->GetClientDimensions().y);
	auto image = CreateRef<Image>();
	Check(image->LoadFromRGBA8(IntVec2(2, 2), {
		255, 255, 255, 255, 40, 80, 180, 255,
		40, 80, 180, 255, 255, 255, 255, 255 }), "2D preview checker image");
	auto texture = CreateRef<TextureResource>();
	texture->m_image = image;
	Check(texture->InitGPUResources(), "2D preview checker texture");
	char const* titles[] = { "2D default", "2D nearest", "2D tint + linear", "3D standard", "Texture2D uniform" };
	for (int index = 0; index < 5; ++index)
	{
		auto* label = MemNew<Label>();
		label->SetText(titles[index]);
		materialLabels.push_back(label);
		label->SetPosition(Vector2(32.f + index * 220.f, height - 132.f));
		overlay->AddNode(label);
		if (index < 3)
		{
			auto* sample = MemNew<TextureRect>();
			sample->SetTexture(texture);
			sample->SetExpandMode(TextureRect::ExpandMode::IgnoreSize);
			sample->SetPosition(Vector2(32.f + index * 220.f, height - 100.f));
			sample->UpdateSize(Vector2(160.f, 80.f));
			if (index != 0)
			{
				auto material = CreateRef<StandardMaterial2D>();
				material->SetTextureFilter(index == 1 ? TextureFilter::Nearest : TextureFilter::Linear);
				material->SetTint(index == 1 ? Color::White : Color(1.f, 128.f / 255.f, 128.f / 255.f));
				sample->SetMaterial(material);
			}
			overlay->AddNode(sample);
			canvasSamples.push_back(sample);
		}
		else if (index == 3)
		{
			auto material = CreateRef<StandardMaterial3D>();
			material->SetTint(Color(1.f, 180.f / 255.f, 60.f / 255.f));
			auto* instance = MemNew<MeshInstance3D>();
			instance->SetMeshResource(makeMesh(Color::White, true));
			instance->SetMaterialOverride(material);
			standardPreview = instance;
			instance->SetLocalScale(Vector3(0.5f, 0.5f, 0.5f));
			instance->SetLocalPosition(Vector3(772.f * 8.f / height, 60.f * 8.f / height, 0.f));
			root->AddNode(instance);
		}
		else
		{
			auto material = CreateRef<ShaderMaterial>();
			material->SetShaderResource(Ref<ShaderResource>(ResourceLoader::Load("res://Textures.mshader")));
			Check(material->SetShaderParameter("albedo", Variant::FromRef(texture.Get())), "preview assigns Texture2D uniform");
			texturePreview = MemNew<MeshInstance3D>();
			texturePreview->SetMeshResource(mesh);
			texturePreview->SetMaterialOverride(material);
			texturePreview->SetLocalScale(Vector3(0.5f, 0.5f, 0.5f));
			texturePreview->SetLocalPosition(Vector3(992.f * 8.f / height, 60.f * 8.f / height, 0.f));
			root->AddNode(texturePreview);
		}
	}

	auto sharedCanvasMaterial = CreateRef<StandardMaterial2D>();
	for (int index = 0; index < 2; ++index)
	{
		auto sampleImage = CreateRef<Image>();
		Check(sampleImage->LoadFromRGBA8(IntVec2(1, 1),
			index == 0 ? std::vector<uint8_t>{255, 0, 0, 255} : std::vector<uint8_t>{0, 255, 0, 255}),
			"shared Canvas material sample image");
		auto sampleTexture = CreateRef<TextureResource>();
		sampleTexture->m_image = sampleImage;
		Check(sampleTexture->InitGPUResources(), "shared Canvas material sample texture");
		auto* sample = MemNew<TextureRect>();
		sample->SetTexture(sampleTexture);
		sample->SetMaterial(sharedCanvasMaterial);
		sample->SetExpandMode(TextureRect::ExpandMode::IgnoreSize);
		sample->SetPosition(Vector2(32.f + index * 32.f, 32.f));
		sample->UpdateSize(Vector2(16.f, 16.f));
		overlay->AddNode(sample);
	}
}

void VerifyImage(App& app, std::filesystem::path const& directory, bool updated = false)
{
	using Microsoft::WRL::ComPtr;
	auto* viewport = static_cast<Viewport*>(app.GetEngine()->m_sceneSystem->GetSceneTree()->GetRoot());
	auto* texture = app.GetEngine()->m_renderServer->GetTextureData(app.GetEngine()->m_renderServer->ViewportGetTexture(viewport->GetViewportRID()));
	Check(texture != nullptr, "rendered viewport texture");
	ComPtr<ID3D11Resource> resource;
	texture->GetShaderResourceView()->GetResource(&resource);
	ComPtr<ID3D11Texture2D> source;
	Check(SUCCEEDED(resource.As(&source)), "viewport texture readback");
	ComPtr<ID3D11Device> device;
	source->GetDevice(&device);
	ComPtr<ID3D11DeviceContext> context;
	device->GetImmediateContext(&context);
	ComPtr<ID3D11Buffer> vertexConstants;
	ComPtr<ID3D11Buffer> pixelConstants;
	context->VSGetConstantBuffers(6, 1, vertexConstants.GetAddressOf());
	context->PSGetConstantBuffers(6, 1, pixelConstants.GetAddressOf());
	Check(!vertexConstants && !pixelConstants, "draws without material constants unbind b6 in both stages");
	D3D11_TEXTURE2D_DESC description;
	source->GetDesc(&description);
	description.Usage = D3D11_USAGE_STAGING;
	description.BindFlags = description.MiscFlags = 0;
	description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	Check(SUCCEEDED(device->CreateTexture2D(&description, nullptr, &staging)), "create readback staging texture");
	context->CopyResource(staging.Get(), source.Get());
	D3D11_MAPPED_SUBRESOURCE mapped;
	Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map rendered image");
	auto pixel = [&](float x, float y)
	{
		UINT column = static_cast<UINT>(x * description.Height / 8.f);
		UINT row = static_cast<UINT>((1.f - y / 8.f) * description.Height);
		auto* value = static_cast<unsigned char*>(mapped.pData) + row * mapped.RowPitch + column * 4;
		return Color(NormalizeByte(value[0]), NormalizeByte(value[1]), NormalizeByte(value[2]), NormalizeByte(value[3]));
	};
	Color canvasRed = pixel(40.f * 8.f / description.Height, 8.f - 40.f * 8.f / description.Height);
	Color canvasGreen = pixel(72.f * 8.f / description.Height, 8.f - 40.f * 8.f / description.Height);
	Color standard = pixel(772.f * 8.f / description.Height, 60.f * 8.f / description.Height);
	Color empty = pixel(2.f, 3.f);
	Color moved = pixel(5.f, 4.f);
	Color original = pixel(5.f, 3.f);
	Color red = pixel(8.f, 3.f);
	Color firstParameter = pixel(2.f, 6.f);
	Color secondParameter = pixel(5.f, 6.f);
	Color mixedParameter = pixel(8.25f, 6.5f);
	std::ofstream image(directory / "preview.ppm", std::ios::binary);
	image << "P6\n" << description.Width << ' ' << description.Height << "\n255\n";
	for (UINT y = 0; y < description.Height; ++y)
	{
		auto* row = static_cast<unsigned char*>(mapped.pData) + y * mapped.RowPitch;
		for (UINT x = 0; x < description.Width; ++x)
		{
			image.write(reinterpret_cast<char const*>(row + x * 4), 3);
		}
	}
	context->Unmap(staging.Get(), 0);
	Check(canvasRed.r > 240.f / 255.f && canvasRed.g < 5.f / 255.f && canvasGreen.g > 240.f / 255.f && canvasGreen.r < 5.f / 255.f,
		"Canvas commands sharing a material retain independent textures");
	Check(standard.r > 100.f / 255.f && standard.g > standard.b && standard.r > standard.g, "standard 3D tint reaches the built-in shader");
	Check(empty.r > 100.f / 255.f && empty.g > 100.f / 255.f && empty.b > 100.f / 255.f, "empty callbacks render default Lit white fallback");
	Check(moved.r > 100.f / 255.f && moved.g > 100.f / 255.f && original.r < 100.f / 255.f, "vertex deformation moves the engine-rendered mesh by one unit");
	Check(red.r > 100.f / 255.f && red.g < 5.f / 255.f && red.b < 5.f / 255.f, "fragment callback renders a lit red surface");
	Check(updated ? firstParameter.b > 100.f / 255.f && firstParameter.g < 5.f / 255.f : firstParameter.g > 100.f / 255.f && firstParameter.b < 5.f / 255.f, "default and runtime parameter values reach GPU");
	Check(secondParameter.r > 100.f / 255.f && secondParameter.g < 5.f / 255.f && secondParameter.b < 5.f / 255.f, "shared Shader keeps material parameters independent");
	Check(mixedParameter.b > 100.f / 255.f && mixedParameter.r < 5.f / 255.f && mixedParameter.g < 5.f / 255.f, "extended vertex and uniform colors reach both GPU stages without quantization or clamping");
}
}

class RenderServerVerification
{
public:
	static void VerifyRenderData(App& app);
	static void VerifyRenderGraph(App& app);
	static void VerifyMainLightShadow(App& app);
	static void VerifyShadowReceiving(App& app, bool preview = false);
	static void VerifyPipelineAndPostProcess(App& app);
	static void VerifyShutdown(App& app);
	static void VerifyDebugGizmos(App& app);
	static void VerifyCanvasGeometry(App& app);
};

void RenderServerVerification::VerifyRenderData(App& app)
{
    auto* server = app.GetEngine()->m_renderServer;
    auto material = CreateRef<ShaderMaterial>();
    auto shader = Ref<ShaderResource>(ResourceLoader::LoadUncached("res://Uniforms.mshader"));
    material->SetShaderResource(shader);
    RID materialRID = server->PrepareMaterial(*material);
    auto originalBytes = server->GetMaterialData(materialRID)->m_parameterBytes;
    Check(materialRID == server->PrepareMaterial(*material), "unchanged material reuses its RID");
    Check(material->SetShaderParameter("rgb", Vector3(0.3f, 0.4f, 0.5f)), "update registered material parameter");
    Check(server->GetMaterialData(materialRID)->m_parameterBytes != originalBytes,
        "draw-time lookup packs the latest parameter values without another submission");
    Check(material->ClearShaderParameterOverride("rgb")
        && server->GetMaterialData(materialRID)->m_parameterBytes == originalBytes, "reset updates registered values");
    auto donor = CreateRef<ShaderMaterial>();
    donor->SetShaderResource(shader);
    Check(donor->SetShaderParameter("rgb", Vector3(0.6f, 0.2f, 0.1f)) && material->MoveFrom(std::move(*donor.Get())),
        "replace existing material contents");
    Check(materialRID == material->GetMaterialRID() && server->GetMaterialData(materialRID)->m_parameterBytes != originalBytes,
        "MoveFrom preserves the material RID and refreshes its data");
    RID shaderRID = shader->GetShaderRID();
    auto replacement = Ref<ShaderResource>(ResourceLoader::LoadUncached("res://Uniforms.mshader"));
    RID donorRID = replacement->GetShaderRID();
    Check(shader->MoveFrom(std::move(*replacement.Get())) && shader->GetShaderRID() == shaderRID
        && server->GetShaderData(donorRID) == nullptr, "shader reload preserves target RID and releases donor registration");
    Check(server->GetMaterialData(materialRID)->m_shader == shaderRID, "material keeps its shader RID after reload");
    auto emptyShader = CreateRef<ShaderResource>();
    Check(!shader->MoveFrom(std::move(*emptyShader.Get())) && shader->GetShaderRID() == shaderRID
        && server->GetShaderData(shaderRID) != nullptr, "invalid shader replacement preserves the working GPU data");
    auto image = CreateRef<::Image>();
    Check(image->LoadFromRGBA8(IntVec2(1, 1), {255, 0, 0, 255}), "texture fixture image");
    auto texture = CreateRef<TextureResource>();
    texture->m_image = image;
    Check(texture->InitGPUResources(), "texture upload");
    RID textureRID = texture->GetTextureRID();
    auto emptyTexture = CreateRef<TextureResource>();
    Check(!texture->MoveFrom(std::move(*emptyTexture.Get())) && texture->GetTextureRID() == textureRID
        && texture->GetDimensions() == IntVec2(1, 1), "failed texture replacement preserves GPU data and image metadata");
    auto surface = CreateRef<StandardMaterial3D>();
    surface->SetDiffuseTexture(texture);
    RID textured = server->PrepareMaterial(*surface);
    Check(image->LoadFromRGBA8(IntVec2(2, 1), {0, 0, 255, 255, 0, 0, 255, 255}) && texture->InitGPUResources(), "refresh texture");
    Check(texture->GetTextureRID() == textureRID && server->GetTextureData(textureRID)->GetDimensions() == IntVec2(2, 1)
        && server->GetMaterialData(textured)->m_textures[0].m_texture == textureRID, "texture refresh keeps stable RID and latest GPU payload");
    image->LoadFromRGBA8(IntVec2(1, 1), {255, 0, 0, 255});
    auto second = CreateRef<TextureResource>();
    second->m_image = image;
    Check(second->InitGPUResources(), "second texture registration");
    surface = nullptr;
    texture = nullptr;
    Check(server->GetMaterialData(textured) == nullptr && server->GetTextureData(textureRID) == nullptr,
        "released resources invalidate their render registrations");
    server->TextureFree(textureRID);
    server->ShaderFree(donorRID);
    Check(server->GetTextureData(second->GetTextureRID()) != nullptr, "stale RID cannot free a newer registration");
    Check(!material->HasMethod("SetBlendMode") && !surface.IsValid(), "materials have no state override API");
    std::printf("RENDER_DATA: PASS stable RIDs, latest values, reload and explicit lifetimes\n");
}

Color ReadPixel(RenderServer& server, RID texture, int x = 20, int y = 32)
{
    using Microsoft::WRL::ComPtr;
    auto* data = server.GetTextureData(texture);
    Check(data != nullptr, "readback texture RID is registered");
    ComPtr<ID3D11Resource> resource;
    data->GetShaderResourceView()->GetResource(&resource);
    ComPtr<ID3D11Texture2D> source;
    Check(SUCCEEDED(resource.As(&source)), "readback resource is a texture");
    D3D11_TEXTURE2D_DESC desc;
    source->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Device> device;
    source->GetDevice(&device);
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(&context);
    ComPtr<ID3D11Texture2D> staging;
    Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "create readback staging texture");
    context->CopyResource(staging.Get(), source.Get());
    D3D11_MAPPED_SUBRESOURCE mapped;
    Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map rendered pixel");
    auto* pixel = static_cast<unsigned char*>(mapped.pData) + mapped.RowPitch * y + 4 * x;
    Color result(pixel[0] / 255.f, pixel[1] / 255.f, pixel[2] / 255.f, pixel[3] / 255.f);
    context->Unmap(staging.Get(), 0);
    return result;
}

void VerifyCanvasTextureRIDs(App& app)
{
    auto& server = *app.GetEngine()->m_renderServer;
    RID viewport = server.ViewportCreate();
    server.ViewportSetResolution(viewport, IntVec2(64, 64));
    server.ViewportSetActive(viewport, true);
    server.ViewportSetClearColor(viewport, Color::Blue);
    RID parent = server.CanvasItemCreate();
    RID item = server.CanvasItemCreate();
    RID layer = server.CanvasLayerCreate();
    server.CanvasLayerSetViewport(layer, viewport);
    server.CanvasItemSetViewport(parent, viewport);
    server.CanvasLayerAddChild(layer, parent);
    server.CanvasItemSetViewport(item, viewport);
    server.CanvasItemSetParent(item, parent);
    server.CanvasItemSetTextureFilter(parent, TextureFilter::Nearest);
    server.CanvasItemSetTextureRepeat(parent, TextureRepeat::Enabled);
    auto image = CreateRef<Image>();
    Check(image->LoadFromRGBA8(IntVec2(2, 1), {255, 0, 0, 255, 0, 255, 0, 255}), "canvas RID fixture image");
    auto texture = CreateRef<TextureResource>();
    texture->m_image = image;
    Check(texture->InitGPUResources(), "canvas RID fixture upload");
    RID textureRID = texture->GetTextureRID();
    Rect2 rect {Vector2::Zero, Vector2(64, 64)};
    auto draw = [&]()
    {
        server.Render();
        return ReadPixel(server, server.ViewportGetTexture(viewport), 20, 32);
    };
    server.CanvasItemAddTextureRect(item, textureRID, rect);
    Check(draw().r > 0.95f, "canvas RID ordinary texture and inherited nearest filter");
    server.CanvasItemClear(item);
    server.CanvasItemAddTextureRectRegion(item, textureRID, rect, Rect2 {Vector2(1, 0), Vector2(1, 1)}, Color::White);
    Check(draw().g > 0.95f, "canvas RID region uses texture dimensions");
    server.CanvasItemClear(item);
    server.CanvasItemAddTextureRect(item, textureRID, rect, true);
    Check(draw().r > 0.95f, "canvas RID tiling uses inherited repeat");
    server.CanvasItemSetTextureRepeat(item, TextureRepeat::Disabled);
    Check(draw().g > 0.95f, "canvas repeat change updates sampler binding");
    server.CanvasItemSetTextureRepeat(item, TextureRepeat::Inherit);
    Check(image->LoadFromRGBA8(IntVec2(1, 1), {0, 255, 0, 255}) && texture->InitGPUResources(), "refresh canvas texture dimensions");
    Check(texture->GetTextureRID() == textureRID && draw().g > 0.95f, "retained command resolves refreshed texture by stable RID");
    texture = nullptr;
    Check(server.GetTextureData(textureRID) == nullptr && draw().b > 0.95f, "command does not retain resource and released RID is skipped");
    server.CanvasItemClear(item);
    server.CanvasItemAddRect(item, AABB2(Vector2::Zero, Vector2(64, 64)), Color::Red);
    Check(draw().r > 0.95f, "untextured canvas rectangle remains visible");
    RID destination = server.ViewportCreate();
    server.ViewportSetResolution(destination, IntVec2(64, 64));
    server.ViewportSetActive(destination, true);
    RID viewportItem = server.CanvasItemCreate();
    RID destinationLayer = server.CanvasLayerCreate();
    server.CanvasLayerSetViewport(destinationLayer, destination);
    server.CanvasItemSetViewport(viewportItem, destination);
    server.CanvasLayerAddChild(destinationLayer, viewportItem);
    server.CanvasItemAddViewportRect(viewportItem, viewport, rect);
    server.Render();
    Check(ReadPixel(server, server.ViewportGetTexture(destination)).r > 0.95f, "viewport RID resolves its output texture");
    server.CanvasItemFree(viewportItem);
    server.CanvasLayerFree(destinationLayer);
    server.ViewportFree(destination);
    server.CanvasItemFree(item);
    server.CanvasItemFree(parent);
    server.CanvasLayerFree(layer);
    server.ViewportFree(viewport);
    std::printf("CANVAS_TEXTURE_RID: PASS sampling, region, tiling, refresh, lifetime and viewport\n");
}

void RenderServerVerification::VerifyCanvasGeometry(App& app)
{
    auto& server = *app.GetEngine()->m_renderServer;
    auto* tree = app.GetEngine()->m_sceneSystem->GetSceneTree();
    auto* probe = MemNew<CanvasRedrawProbe>();
    tree->GetRoot()->AddNode(probe);
    probe->color = Color::Green;
    probe->QueueRedraw();
    probe->color = Color::Blue;
    probe->QueueRedraw();
    Check(probe->draws == 0, "redraw requests defer drawing until the flush");
    tree->FlushCanvasRedraw();
    Check(probe->draws == 1 && probe->drawnColor == Color::Blue,
        "multiple redraw requests preserve the final state in one draw");
    probe->requestAgain = true;
    probe->QueueRedraw();
    tree->FlushCanvasRedraw();
    Check(probe->draws == 2, "drawing cannot recursively flush its new redraw request");
    tree->FlushCanvasRedraw();
    Check(probe->draws == 3, "a redraw requested while drawing survives for the next flush");
    probe->QueueRedraw();
    probe->LeaveTree();
    tree->FlushCanvasRedraw();
    Check(probe->draws == 3, "detached nodes are not redrawn by stale requests");
    probe->EnterTree(tree);
    tree->FlushCanvasRedraw();
    Check(probe->draws == 4, "reentering the tree schedules fresh drawing");
    probe->QueueRedraw();
    ObjectID probeID = probe->GetObjectID();
    probe->QueueFree();
    tree->FlushCanvasRedraw();
    Check(probe->draws == 4, "nodes queued for deletion are not redrawn");
    tree->FlushPendingNode();
    tree->FlushCanvasRedraw();
    Check(ObjectDatabase::GetInstance<CanvasItem>(probeID) == nullptr,
        "destroyed redraw requests resolve safely by ObjectID");
    std::printf("CANVAS_REDRAW: PASS coalescing, final state, deferred recursion, exit, reentry and deletion\n");

    ViewportData data;
    server.ResizeViewport(&data, IntVec2(64, 64));
    data.m_clearColor = Color::Blue;
    RID viewport = server.ViewportCreate();
    std::vector<RID> layers;
    std::vector<RID> items;
    for (int index = 0; index < 2; ++index)
    {
        RID layer = server.CanvasLayerCreate();
        server.CanvasLayerSetViewport(layer, viewport);
        layers.push_back(layer);
    }
    for (int index = 0; index < 3; ++index)
    {
        RID item = server.CanvasItemCreate();
        server.CanvasItemSetViewport(item, viewport);
        server.CanvasItemSetTextureFilter(item, TextureFilter::Nearest);
        if (index == 1)
        {
            server.CanvasItemSetParent(item, items[0]);
        }
        else
        {
            server.CanvasLayerAddChild(layers[index == 0 ? 0 : 1], item);
        }
        items.push_back(item);
    }
    auto clear = [&]()
    {
        for (RID item : items)
        {
            server.CanvasItemClear(item);
        }
    };
    auto draw = [&](size_t expectedDraws)
    {
        server.PrepareViewportData(&data);
        for (RID layer : layers)
        {
            server.PrepareCanvasLayerRequests(layer, viewport, &data);
        }
        Check(data.m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)].size() == expectedDraws,
            "Canvas commands preserve expected request boundaries");
        uint64_t before = server.m_renderBackend->GetDrawCallCount();
        server.RenderViewport(&data);
        Check(server.m_renderBackend->GetDrawCallCount() - before == expectedDraws,
            "Canvas requests produce the expected number of actual backend Draw calls");
    };
    auto pixel = [&](int x, int y = 32)
    {
        return ReadPixel(server, data.m_viewportOutputTexture, x, y);
    };
    AABB2 full(Vector2::Zero, Vector2(64, 64));
    Rect2 fullRect{Vector2::Zero, Vector2(64, 64)};
    for (int index = 0; index < 1000; ++index)
    {
        server.CanvasItemAddRect(items[0], full, index % 2 == 0 ? Color::Red : Color::Green);
    }
    draw(1000);
    Check(pixel(32).g > 0.95f, "1000 independent rectangles retain submission order without automatic batching");
    clear();
    server.CanvasItemAddRect(items[0], AABB2(Vector2(32, 0), Vector2(64, 64)), Color::Red);
    draw(1);
    Check(pixel(16).b > 0.95f && pixel(48).r > 0.95f, "replacement geometry draws no stale vertices");
    clear();
    draw(0);
    Check(pixel(48).b > 0.95f, "cleared commands draw no retained geometry");

    server.CanvasItemAddRect(items[0], full, Color::Red);
    server.CanvasItemAddRect(items[1], AABB2(Vector2(24, 0), Vector2(64, 64)), Color::Green);
    server.CanvasItemAddRect(items[2], AABB2(Vector2(48, 0), Vector2(64, 64)), Color::White);
    draw(3);
    Check(pixel(8).r > 0.95f && pixel(32).g > 0.95f && pixel(56).r > 0.95f && pixel(56).g > 0.95f,
        "independent rectangles preserve parent, child and CanvasLayer order");
    auto tint = CreateRef<StandardMaterial2D>();
    tint->SetTint(Color::Red);
    server.CanvasItemSetMaterial(items[2], tint);
    draw(3);
    Check(pixel(56).r > 0.95f && pixel(56).g < 0.05f, "material changes use the latest tint without rebuilding geometry");
    server.CanvasItemSetMaterial(items[2], Ref<MaterialResource>{});
    server.CanvasItemSetVisible(items[0], false);
    draw(1);
    Check(pixel(8).b > 0.95f && pixel(56).r > 0.95f, "hidden parent removes its subtree without hiding later layers");
    server.CanvasItemSetVisible(items[0], true);
    clear();

    auto font = FontResource::CreateDefault();
    auto& text = *app.GetEngine()->m_textServer;
    RID fontRID = font->GetFontRID();
    auto glyph = [&](char32_t codepoint, int size)
    {
        auto result = text.GetOrCreateGlyphTexture(fontRID, text.GetGlyphIndex(fontRID, codepoint), size);
        Check(result != nullptr, "glyph cache returns a result");
        return result;
    };
    auto a = glyph(U'A', 24);
    RID atlas = a->m_texture->GetTextureRID();
    Rect2 aRegion = a->m_sourceRect;
    auto oldImage = a->m_texture->GetImage();
    auto b = glyph(U'B', 24);
    auto c = glyph(U'C', 24);
    Check(a->m_texture == b->m_texture && b->m_texture == c->m_texture
        && a->m_texture->GetTextureRID() == atlas && a->m_sourceRect.m_position == aRegion.m_position,
        "different glyphs share a stable atlas RID and keep existing regions after refresh");
    auto currentImage = a->m_texture->GetImage();
    for (int row = 0; row < a->m_bitmap.m_height; ++row)
    {
        for (int column = 0; column < a->m_bitmap.m_width; ++column)
        {
            int x = static_cast<int>(aRegion.m_position.x) + column;
            int y = static_cast<int>(aRegion.m_position.y) + row;
            Check(oldImage->GetColorAt(x, y) == currentImage->GetColorAt(x, y),
                "adding glyphs preserves earlier atlas pixels");
        }
    }
    Check(glyph(U'A', 24) == a && a->m_texture->GetImage() == currentImage,
        "cached glyphs do not refresh the atlas");
    Check(!glyph(U' ', 24)->m_texture.IsValid(), "spaces need no atlas allocation");
    Check(glyph(U'A', 25)->m_texture != a->m_texture, "different sizes use separate atlas pages");
    std::vector<Vertex> glyphVertices;
    std::vector<unsigned int> glyphIndices;
    int index = 0;
    IntVec2 dimensions = a->m_texture->GetDimensions();
    for (auto entry : {a, b, c})
    {
        Vector2 minimum(index++ * 20.f, 0.f);
        Rect2 const& source = entry->m_sourceRect;
        Vector2 uvMin(source.m_position.x / dimensions.x, source.m_position.y / dimensions.y);
        Vector2 uvMax((source.m_position.x + source.m_size.x) / dimensions.x,
            (source.m_position.y + source.m_size.y) / dimensions.y);
        AddVertsForAABB2D(glyphVertices, glyphIndices, AABB2(minimum, minimum + source.m_size),
            Color::White, uvMin, uvMax);
    }
    server.CanvasItemAddTriangles(items[0], glyphVertices, glyphIndices, a->m_texture);
    draw(1);
    auto const& geometry = data.m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)][0];
    Check(geometry.m_vertexBuffer->GetCount() == 12 && geometry.m_indexBuffer->GetCount() == 18,
        "three glyphs use four vertices and six indices each");
    uint64_t uploads = server.m_renderBackend->GetGeometryUploadCount();
    draw(1);
    Check(server.m_renderBackend->GetGeometryUploadCount() == uploads,
        "unchanged indexed text reuses GPU contents without uploads");
    server.CanvasItemSetPosition(items[0], Vector2(1, 0));
    draw(1);
    Check(server.m_renderBackend->GetGeometryUploadCount() == uploads + 1,
        "moving indexed text updates vertices while reusing unchanged indices");
    server.CanvasItemSetPosition(items[0], Vector2::Zero);
    draw(1);
    uploads = server.m_renderBackend->GetGeometryUploadCount();
    auto d = glyph(U'D', 24);
    draw(1);
    Check(server.m_renderBackend->GetGeometryUploadCount() == uploads && d->m_texture == a->m_texture,
        "adding a glyph to a stable atlas preserves existing text geometry");
    for (int row = 0; row < a->m_bitmap.m_height; ++row)
    {
        for (int column = 0; column < a->m_bitmap.m_width; ++column)
        {
            float alpha = a->m_bitmap.m_pixels[row * a->m_bitmap.m_width + column] / 255.f;
            auto actual = pixel(column, row);
            Check(std::abs(actual.r - alpha) < 0.02f && actual.b > 0.98f,
                "indexed glyph geometry samples correct GPU alpha after whole-atlas refresh");
        }
    }
    clear();

    auto firstLarge = glyph(U'W', 800);
    RID largeAtlas = firstLarge->m_texture->GetTextureRID();
    bool secondPage = false;
    for (char32_t letter = U'A'; letter <= U'Z'; ++letter)
    {
        auto entry = glyph(letter, 800);
        if (entry->m_texture->GetTextureRID() != largeAtlas)
        {
            secondPage = true;
            break;
        }
    }
    Check(secondPage && firstLarge->m_texture->GetTextureRID() == largeAtlas,
        "full atlas allocates another page without invalidating previous glyphs");
    server.CanvasItemAddTextureRectRegion(items[0], largeAtlas, fullRect, firstLarge->m_sourceRect, Color::White);
    draw(1);
    clear();
    auto oversized = glyph(U'W', 2000);
    Check(oversized->m_texture->GetDimensions().x >= oversized->m_bitmap.m_width + 2
        && oversized->m_texture->GetDimensions().y >= oversized->m_bitmap.m_height + 2,
        "oversized glyph receives a page large enough for its padding");
    font = nullptr;
    Check(server.GetTextureData(atlas) == nullptr && server.GetTextureData(largeAtlas) == nullptr,
        "releasing a font frees its atlas textures");
    std::printf("FONT_ATLAS: PASS shared glyph Draw, GPU pixels, cache, sizes, spaces, page rollover and lifetime\n");

    auto makeTexture = [](IntVec2 size, std::vector<uint8_t> const& bytes)
    {
        auto image = CreateRef<Image>();
        Check(image->LoadFromRGBA8(size, bytes), "Canvas batch fixture image");
        auto texture = CreateRef<TextureResource>();
        texture->m_image = image;
        Check(texture->InitGPUResources(), "Canvas batch fixture upload");
        return texture;
    };
    auto xTexture = makeTexture(IntVec2(2, 1), {255, 0, 0, 255, 0, 255, 0, 255});
    auto yTexture = makeTexture(IntVec2(1, 1), {0, 0, 255, 255});
    RID x = xTexture->GetTextureRID();
    RID y = yTexture->GetTextureRID();
    for (int index = 0; index < 4; ++index)
    {
        server.CanvasItemAddTextureRect(items[0], index == 2 ? y : x,
            Rect2{Vector2(index * 16.f, 0), Vector2(16, 64)});
    }
    draw(4);
    Check(pixel(2).r > 0.95f && pixel(14).g > 0.95f && pixel(20).r > 0.95f
        && pixel(40).b > 0.95f && pixel(62).g > 0.95f,
        "X X Y X creates four independent draws and every rectangle retains its own zero-to-one UVs");
    clear();
    server.CanvasItemAddTextureRect(items[0], x, fullRect);
    server.CanvasItemAddTextureRect(items[1], x, Rect2{Vector2(32, 0), Vector2(32, 64)});
    draw(2);
    server.CanvasItemSetTextureFilter(items[1], TextureFilter::Linear);
    draw(2);
    server.CanvasItemSetTextureRepeat(items[1], TextureRepeat::Enabled);
    draw(2);
    server.CanvasItemSetTextureFilter(items[1], TextureFilter::Nearest);
    server.CanvasItemSetTextureRepeat(items[1], TextureRepeat::Disabled);
    draw(2);
    clear();

    server.CanvasItemAddTextureRectRegion(items[0], x, Rect2{Vector2::Zero, Vector2(32, 64)},
        Rect2{Vector2(1, 0), Vector2(1, 1)}, Color::White);
    server.CanvasItemAddTextureRect(items[0], x, Rect2{Vector2(64, 0), Vector2(-32, 64)});
    draw(2);
    Check(pixel(8).g > 0.95f && pixel(36).g > 0.95f && pixel(60).r > 0.95f,
        "region and flipped rectangle UVs remain correct");
    clear();
    server.CanvasItemSetClip(items[0], true, Vector2(32, 64));
    server.CanvasItemAddTextureRect(items[0], x, fullRect);
    draw(1);
    Check(pixel(24).r > 0.95f && pixel(48).b > 0.95f, "CPU clipping preserves interpolated texture coordinates");
    server.CanvasItemSetClip(items[0], false, Vector2::Zero);
    server.CanvasItemSetChildrenClip(items[0], true, Vector2(32, 64));
    clear();
    server.CanvasItemAddRect(items[1], full, Color::Green);
    server.CanvasItemAddRect(items[2], AABB2(Vector2(48, 0), Vector2(64, 64)), Color::Red);
    draw(2);
    Check(pixel(16).g > 0.95f && pixel(40).b > 0.95f && pixel(56).r > 0.95f,
        "parent clipping does not clip independent later layers");
    server.CanvasItemSetChildrenClip(items[0], false, Vector2::Zero);
    clear();

    server.CanvasItemAddTextureRect(items[0], x, fullRect);
    server.CanvasItemAddTriangles(items[0], {
        Vertex(Vector3(0, 0, 0), Color::Green), Vertex(Vector3(64, 0, 0), Color::Green),
        Vertex(Vector3(0, 64, 0), Color::Green)});
    server.CanvasItemAddRect(items[0], AABB2(Vector2(48, 0), Vector2(64, 64)), Color::Red);
    draw(3);
    Check(pixel(8, 8).g > 0.95f && pixel(8, 8).r < 0.05f && pixel(56).r > 0.95f,
        "triangles break rectangle batches and bind white instead of the previous image");
    clear();
    server.CanvasItemAddRect(items[0], full, Color::Red);
    server.CanvasItemAddRect(items[0], full, Color(0, 1, 0, 0.5f));
    draw(2);
    Check(std::abs(pixel(32).r - 0.5f) < 0.02f && std::abs(pixel(32).g - 0.5f) < 0.02f,
        "independent commands preserve alpha overlap order");

    RenderRequest invalid = data.m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)][0];
    RenderGraph graph;
    auto& pass = graph.AddRasterPass("CanvasInvalidBinding");
    pass.SetColorAttachment(0, data.m_viewportOutputTexture);
    invalid.m_canvas->m_samplerMode = static_cast<SamplerMode>(-1);
    Check(!server.ExecuteRenderRequest(&invalid, &pass, RID::Invalid), "invalid Canvas sampler is rejected");
    invalid.m_canvas = CanvasDrawData{data.m_viewportOutputTexture, SamplerMode::POINT_CLAMP};
    Check(!server.ExecuteRenderRequest(&invalid, &pass, RID::Invalid), "Canvas cannot sample its output attachment");
    invalid.m_canvas = CanvasDrawData{x, SamplerMode::POINT_CLAMP};
    xTexture = nullptr;
    Check(!server.ExecuteRenderRequest(&invalid, &pass, RID::Invalid), "stale Canvas texture in a recorded request is rejected");

    clear();
    xTexture = makeTexture(IntVec2(2, 1), {255, 0, 0, 255, 0, 255, 0, 255});
    std::vector<Vertex> quad;
    std::vector<unsigned int> quadIndices;
    AddVertsForAABB2D(quad, quadIndices, full, Color::White, Vector2::Zero, Vector2::One);
    server.CanvasItemAddTriangles(items[0], quad, {0, 1, 99}, xTexture);
    server.CanvasItemAddTriangles(items[0], quad, {0, 1}, xTexture);
    draw(0);
    Check(data.m_renderRequests[static_cast<size_t>(RenderRequestPass::UI)].empty(),
        "invalid indexed geometry produces no draw requests");
    server.CanvasItemAddTriangles(items[1], quad, quadIndices, xTexture);
    server.CanvasItemSetChildrenClip(items[0], true, Vector2(32, 64));
    draw(1);
    Check(pixel(24).r > 0.95f && pixel(48).b > 0.95f,
        "indexed geometry preserves UVs when clipped by its parent");
    uploads = server.m_renderBackend->GetGeometryUploadCount();
    draw(1);
    Check(server.m_renderBackend->GetGeometryUploadCount() == uploads,
        "unchanged clipped geometry does not rebuild buffers");
    server.CanvasItemSetChildrenClip(items[0], true, Vector2(0, 64));
    draw(0);
    server.CanvasItemSetChildrenClip(items[0], true, Vector2(32, 64));
    draw(1);
    Check(pixel(24).r > 0.95f, "fully clipped indexed geometry returns when the clip expands");
    server.CanvasItemSetChildrenClip(items[0], false, Vector2::Zero);
    server.CanvasItemSetPosition(items[0], Vector2(16, 0));
    draw(1);
    Check(pixel(8).b > 0.95f && pixel(24).r > 0.95f,
        "parent movement invalidates child geometry without redrawing commands");
    server.CanvasItemSetPosition(items[0], Vector2::Zero);
    clear();
    server.CanvasItemAddRect(items[0], full, Color::Red);
    draw(1);
    uploads = server.m_renderBackend->GetGeometryUploadCount();
    draw(1);
    Check(server.m_renderBackend->GetGeometryUploadCount() == uploads,
        "ordinary rectangles cache their geometry independently");

    clear();
    auto retainedTexture = makeTexture(IntVec2(1, 1), {255, 0, 0, 255});
    RID retainedRID = retainedTexture->GetTextureRID();
    server.CanvasItemAddTriangles(items[0], quad, quadIndices, retainedTexture);
    retainedTexture = nullptr;
    draw(1);
    Check(server.GetTextureData(retainedRID) != nullptr && pixel(24).r > 0.95f,
        "indexed commands retain their source texture while commands remain alive");
    clear();
    draw(0);
    Check(server.GetTextureData(retainedRID) == nullptr,
        "clearing indexed commands releases their final texture reference");

    server.CanvasItemAddTextureRectRegion(items[0], xTexture->GetTextureRID(), fullRect,
        Rect2{Vector2::Zero, Vector2(1, 1)}, Color::White);
    draw(1);
    Check(pixel(48).r > 0.95f, "region starts by sampling the first texel");
    auto resizedImage = CreateRef<Image>();
    Check(resizedImage->LoadFromRGBA8(IntVec2(1, 1), {0, 255, 0, 255}), "resized region image");
    xTexture->m_image = resizedImage;
    Check(xTexture->InitGPUResources(), "texture refresh preserves its existing RID");
    uploads = server.m_renderBackend->GetGeometryUploadCount();
    draw(1);
    Check(server.m_renderBackend->GetGeometryUploadCount() == uploads + 1 && pixel(48).g > 0.95f,
        "texture dimension changes invalidate cached region UVs");
    std::printf("CANVAS_CACHE: PASS static uploads=0, moving text VB uploads=1, unchanged IB uploads=0\n");

    for (RID item : items)
    {
        server.CanvasItemFree(item);
    }
    for (RID layer : layers)
    {
        server.CanvasLayerFree(layer);
    }
    server.ViewportFree(viewport);
    server.DestroyViewportResources(&data);
    std::printf("CANVAS_GEOMETRY: PASS independent rectangles, indexed text, boundaries, UVs, clipping, lifetime and cache\n");
}

void RenderServerVerification::VerifyMainLightShadow(App& app)
{
    CameraData viewCamera;
    viewCamera.m_size = 20.f;
    viewCamera.m_nearZ = 1.f;
    viewCamera.m_farZ = 100.f;
    for (CameraMode mode : {CameraMode::Perspective, CameraMode::Orthographic})
    {
        viewCamera.m_mode = mode;
        Projection view(viewCamera, 1.f);
        auto project = [&](Vector4 const& position)
        {
            return view.GetRenderToClipTransform().TransformHomogeneous3D(
                view.GetCameraToRenderTransform().TransformHomogeneous3D(position));
        };
        Vector4 center = project(Vector4(25.f, 0.f, 0.f, 1.f));
        Vector4 corner = project(Vector4(25.f, -5.f, 5.f, 1.f));
        Vector4 restored = view.GetClipToCameraTransform().TransformHomogeneous3D(corner);
        Vector4 nearPoint = project(Vector4(1.f, 0.f, 0.f, 1.f));
        Vector4 farPoint = project(Vector4(100.f, 0.f, 0.f, 1.f));
        Check(std::abs(center.x) < 0.001f && std::abs(center.y) < 0.001f && center.w > 0.f
            && corner.x > 0.f && corner.y > 0.f,
            "both 3D camera modes face +X, keep +Z up and center their view");
        Check(std::abs(nearPoint.z / nearPoint.w) < 0.001f
            && std::abs(farPoint.z / farPoint.w - 1.f) < 0.001f
            && std::abs(restored.x / restored.w - 25.f) < 0.001f
            && std::abs(restored.y / restored.w + 5.f) < 0.001f
            && std::abs(restored.z / restored.w - 5.f) < 0.001f,
            "3D projection preserves depth endpoints and clip-to-camera reconstruction");
    }

    auto& server = *app.GetEngine()->m_renderServer;
    ViewportData viewport;
    server.ResizeViewport(&viewport, IntVec2(64, 32));
    RID shadowMap = viewport.m_render3D.m_mainLightShadowMap;
    Check(server.GetTextureData(shadowMap)->m_dimensions == IntVec2(1024, 1024),
        "viewport owns a square shadow map independent of output size");
    server.ResizeViewport(&viewport, IntVec2(80, 40));
    Check(viewport.m_render3D.m_mainLightShadowMap == shadowMap
        && server.GetTextureData(shadowMap)->m_dimensions == IntVec2(1024, 1024),
        "viewport resize preserves the fixed shadow map");
    server.ResizeViewport(&viewport, IntVec2(64, 32));

    auto shadowShader = server.GetBuiltinShaderResource("ShadowCast", BuiltinShaders::ShadowCast);
    Check(shadowShader.IsValid(), "built-in shadow shader compiles");
    ShaderConfig config;
    config.m_depthMode = DepthMode::DISABLED;
    config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
    auto copy = server.GetBuiltinShaderResource("ShadowDepthCopy", BuiltinShaders::PostProcessCopy, config);
    auto ordinary = server.GetBuiltinShaderResource("ShadowOrdinary", BuiltinShaders::DefaultUnlit, config);
    MaterialData material;
    material.m_shader = ordinary->GetShaderRID();
    material.m_tint = Color::Green;
    RID materialRID = server.MaterialCreateTransient(material);
    Vertex vertices[] = {
        Vertex(Vector3(0, 0, 0), Color::White), Vertex(Vector3(0, -10, 0), Color::White), Vertex(Vector3(0, -10, 10), Color::White),
        Vertex(Vector3(0, 0, 0), Color::White), Vertex(Vector3(0, -10, 10), Color::White), Vertex(Vector3(0, 0, 10), Color::White),
        Vertex(Vector3(0, 0, 0), Color::White), Vertex(Vector3(0, -10, 10), Color::White), Vertex(Vector3(0, -10, 0), Color::White),
        Vertex(Vector3(0, 0, 0), Color::White), Vertex(Vector3(0, 0, 10), Color::White), Vertex(Vector3(0, -10, 10), Color::White),
    };
    VertexBuffer* buffer = server.CreateVertexBuffer(vertices, sizeof(vertices), sizeof(Vertex));
    RenderRequest request;
    request.m_vertexBuffer = buffer;
    request.m_modelToWorld = Matrix4x4::MakeTranslation3D(Vector3(25, 8, -8));
    request.m_canvas = CanvasDrawData{RID::Invalid, static_cast<SamplerMode>(-1)};
    ViewportData::RenderRequestArray requests;
    requests[static_cast<size_t>(RenderRequestPass::Opaque)] = {request};
    RenderFrameData frame;
    frame.m_renderRequests = &requests;
    frame.m_mainLightShadowMap = shadowMap;
    frame.m_shadowCastShader = shadowShader->GetShaderRID();
    MainLightShadowCastPass shadowPass;
    RenderGraph graph;
    shadowPass.Record(&graph, &frame);
    Check(server.ExecuteRenderGraph(&graph), "no main light records no shadow work");
    frame.m_hasMainLight = true;
    CameraData lightCamera;
    lightCamera.m_mode = CameraMode::Orthographic;
    lightCamera.m_size = 20.f;
    lightCamera.m_nearZ = 0.1f;
    lightCamera.m_farZ = 100.f;
    frame.m_mainLightProjection = Projection(lightCamera, 1.f);
    shadowPass.Record(&graph, &frame);
    requests = {};
    frame = {};
    auto& sample = graph.AddFullscreenPass("SampleShadowDepth");
    sample.SetColorAttachment(0, viewport.m_viewportOutputTexture);
    sample.DrawFullscreen(copy->GetShaderRID(), {{0, shadowMap}});

    CameraData camera;
    camera.m_mode = CameraMode::Orthographic;
    camera.m_size = 40.f;
    camera.m_nearZ = 0.f;
    camera.m_farZ = 100.f;
    auto& normal = graph.AddRasterPass("OrdinaryAfterShadow");
    normal.SetProjection(Projection(camera, 1.f));
    normal.SetColorAttachment(0, viewport.m_render3D.m_sceneColorTexture, Color::Blue);
    request.m_material = materialRID;
    request.m_canvas.reset();
    normal.DrawRequests({request});
    Check(server.ExecuteRenderGraph(&graph), "shadow override draws without a material or valid material bindings");
    float expectedDepth = (25.f - 0.1f) / (100.f - 0.1f);
    Check(std::abs(ReadPixel(server, viewport.m_viewportOutputTexture, 16, 24).r - expectedDepth) < 0.01f
        && ReadPixel(server, viewport.m_viewportOutputTexture, 48, 8).r > 0.99f,
        "depth-only pass writes model-transformed geometry and preserves clear depth outside it");
    Check(ReadPixel(server, viewport.m_render3D.m_sceneColorTexture, 24, 20).g > 0.95f
        && ReadPixel(server, viewport.m_render3D.m_sceneColorTexture, 8, 28).b > 0.95f,
        "ordinary draws restore material, projection and the smaller target viewport");

    RID cameraRID = server.CameraCreate();
    server.CameraSetOrthographic(cameraRID, 40.f, 0.f, 100.f);
    viewport.m_render3D.m_camera = cameraRID;
    Instance3D lightInstance;
    LightData light;
    light.m_type = LightType::Directional;
    viewport.m_render3D.m_directionalLight = {&lightInstance, &light};
    viewport.m_renderRequests[static_cast<size_t>(RenderRequestPass::Opaque)] = {request};
    server.RenderViewport(&viewport);
    Check(ReadPixel(server, viewport.m_viewportOutputTexture, 28, 20).g > 0.95f,
        "viewport shadow recording preserves the subsequent scene rendering");
    graph.Reset();
    auto& integratedSample = graph.AddFullscreenPass("IntegratedShadowDepth");
    integratedSample.SetColorAttachment(0, viewport.m_viewportOutputTexture);
    integratedSample.DrawFullscreen(copy->GetShaderRID(), {{0, shadowMap}});
    Check(server.ExecuteRenderGraph(&graph)
        && std::abs(ReadPixel(server, viewport.m_viewportOutputTexture, 16, 24).r - expectedDepth) < 0.01f,
        "viewport frame preparation supplies the main light, shadow target and built-in shader");
    auto* sceneTree = app.GetEngine()->m_sceneSystem->GetSceneTree();
    auto* root = static_cast<Viewport*>(sceneTree->GetRoot());
    auto* grid = MemNew<EditorWorldGrid3D>();
    auto* axisX = MemNew<EditorWorldAxis3D>(Vector3::Zero, Vector3(100, 0, 0), Color::Red);
    auto* axisZ = MemNew<EditorWorldAxis3D>(Vector3::Zero, Vector3(0, 0, 100), Color::Blue);
    root->AddNode(grid);
    root->AddNode(axisX);
    root->AddNode(axisZ);
    sceneTree->FlushPendingNode();
    viewport.m_render3D.m_scenario = root->GetScenarioRID();
    server.PrepareViewportData(&viewport);
    auto const& editorRequests = viewport.m_renderRequests[static_cast<size_t>(RenderRequestPass::Transparent)];
    Check(viewport.m_renderRequests[static_cast<size_t>(RenderRequestPass::Opaque)].empty()
        && editorRequests.size() == 3,
        "real editor grid and main axes join the transparent queue, never the shadow caster list");
    for (auto const& editorRequest : editorRequests)
    {
        auto* editorMaterial = server.GetMaterialData(editorRequest.m_material);
        Check(editorMaterial != nullptr
            && server.GetShaderData(editorMaterial->m_shader)->m_config.m_depthMode == DepthMode::READ_ONLY_LESS_EQUAL,
            "editor grid and main axes test opaque depth without writing it");
    }
    viewport.m_render3D.m_directionalLight = {&lightInstance, &light};
    server.RenderViewport(&viewport);
    graph.Reset();
    auto& editorDepth = graph.AddFullscreenPass("EditorGizmoShadowExclusion");
    editorDepth.SetColorAttachment(0, viewport.m_viewportOutputTexture);
    editorDepth.DrawFullscreen(copy->GetShaderRID(), {{0, shadowMap}});
    Check(server.ExecuteRenderGraph(&graph)
        && ReadPixel(server, viewport.m_viewportOutputTexture, 32, 16).r > 0.99f,
        "editor-only scene leaves main light shadow depth clear");
    grid->QueueFree();
    axisX->QueueFree();
    axisZ->QueueFree();
    sceneTree->FlushPendingNode();
    server.CameraFree(cameraRID);

    graph.Reset();
    auto released = server.GetBuiltinShaderResource("ReleasedShadow", BuiltinShaders::ShadowCast);
    RID releasedRID = released->GetShaderRID();
    server.ShaderFree(releasedRID);
    auto& invalid = graph.AddRasterPass("InvalidShadowOverride");
    invalid.SetProjection(Projection(camera, 1.f));
    invalid.SetDepthAttachment(shadowMap);
    invalid.DrawRequests({request}, releasedRID);
    Check(!server.ExecuteRenderGraph(&graph), "released shader override fails without falling back to material");
    graph.Reset();
    server.DestroyViewportResources(&viewport);
    Check(!viewport.m_render3D.m_mainLightShadowMap.IsValid() && server.GetTextureData(shadowMap) == nullptr,
        "viewport destruction releases its shadow map");
    server.MaterialFree(materialRID);
    delete buffer;
}


void RenderServerVerification::VerifyShadowReceiving(App& app, bool preview)
{
    auto& server = *app.GetEngine()->m_renderServer;
    ViewportData viewport;
    server.ResizeViewport(&viewport, IntVec2(128, 64));
    RID camera = server.CameraCreate();
    server.CameraSetOrthographic(camera, 20.f, 0.1f, 100.f);
    server.CameraSetTransform(camera, Matrix4x4(Vector3(-1, 0, 0), Vector3(0, -1, 0), Vector3(0, 0, 1), Vector3(40, 0, 0)));
    viewport.m_render3D.m_camera = camera;
    Instance3D lightInstance;
    LightData light;
    light.m_type = LightType::Directional;
    light.m_intensity = 0.6f;
    viewport.m_render3D.m_directionalLight = {&lightInstance, &light};
    ShaderConfig config;
    config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
    std::string source = BuiltinShaders::BuildSurfaceShaderSource(
        "void vertex(inout VertexContext v) {}\nvoid fragment(inout FragmentContext f) {}\n", "ShadowReceiving");
    auto lit = server.GetBuiltinShaderResource("ShadowReceivingLit", source, config);
    auto begin = source.find("output.color = float4(f.color.rgb * lighting.diffuse");
    auto end = source.find(';', begin);
    source.replace(begin, end - begin + 1,
        "output.color = float4(ComputeMainLightVisibility(input.worldPos).xxx, 1.f);");
    auto mask = server.GetBuiltinShaderResource("ShadowReceivingMask", source, config);
    Check(lit.IsValid() && mask.IsValid(), "shadow receiving shaders compile");
    MaterialData material;
    material.m_shader = mask->GetShaderRID();
    RID maskMaterial = server.MaterialCreateTransient(material);
    material.m_shader = lit->GetShaderRID();
    RID litMaterial = server.MaterialCreateTransient(material);
    material.m_tint = Color(0.5f, 1.f, 1.f, 1.f);
    RID tintedMaterial = server.MaterialCreateTransient(material);
    auto plane = [&](float x, float halfSize)
    {
        std::vector<Vertex> vertices;
        for (auto yz : {Vector2(-halfSize, -halfSize), Vector2(halfSize, -halfSize), Vector2(halfSize, halfSize),
                        Vector2(-halfSize, -halfSize), Vector2(halfSize, halfSize), Vector2(-halfSize, halfSize)})
        {
            vertices.emplace_back(Vector3(x, yz.x, yz.y), Color::White, Vector2::Zero,
                Vector3(0, 1, 0), Vector3(0, 0, 1), Vector3(-1, 0, 0));
        }
        return server.CreateVertexBuffer(vertices.data(), vertices.size() * sizeof(Vertex), sizeof(Vertex));
    };
    VertexBuffer* receiver = plane(30.f, 16.f);
    std::vector<Vertex> boxVertices;
    AddVertsForAABB3D(boxVertices, AABB3(Vector3(24, -1.5f, -1.5f), Vector3(25, 1.5f, 1.5f)), Color::White);
    VertexBuffer* caster = server.CreateVertexBuffer(boxVertices.data(), boxVertices.size() * sizeof(Vertex), sizeof(Vertex));
    RenderRequest receiverRequest;
    receiverRequest.m_vertexBuffer = receiver;
    receiverRequest.m_material = maskMaterial;
    RenderRequest casterRequest;
    casterRequest.m_vertexBuffer = caster;
    casterRequest.m_material = litMaterial;
    auto& opaque = viewport.m_renderRequests[static_cast<size_t>(RenderRequestPass::Opaque)];
    auto draw = [&]()
    {
        server.RenderViewport(&viewport);
        return ReadPixel(server, viewport.m_viewportOutputTexture, 64, 32);
    };
    opaque = {casterRequest, receiverRequest};
    Color maskCenter = draw();
    std::printf("SHADOW_PIXELS center=%f lit=%f outside=%f\n", maskCenter.r,
        ReadPixel(server, viewport.m_viewportOutputTexture, 80, 32).r,
        ReadPixel(server, viewport.m_viewportOutputTexture, 104, 32).r);
    Check(maskCenter.r < 0.01f
        && ReadPixel(server, viewport.m_viewportOutputTexture, 80, 32).r > 0.99f
        && ReadPixel(server, viewport.m_viewportOutputTexture, 104, 32).r > 0.99f,
        "binary shadow covers the occluded receiver and leaves lit and out-of-coverage points white");
    auto capture = [&]()
    {
        using Microsoft::WRL::ComPtr;
        ComPtr<ID3D11Resource> resource;
        server.GetTextureData(viewport.m_viewportOutputTexture)->GetShaderResourceView()->GetResource(&resource);
        ComPtr<ID3D11Texture2D> sourceTexture;
        Check(SUCCEEDED(resource.As(&sourceTexture)), "shadow capture texture");
        D3D11_TEXTURE2D_DESC desc;
        sourceTexture->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Device> device;
        sourceTexture->GetDevice(&device);
        ComPtr<ID3D11DeviceContext> context;
        device->GetImmediateContext(&context);
        ComPtr<ID3D11Texture2D> staging;
        Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "shadow capture staging");
        context->CopyResource(staging.Get(), sourceTexture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped;
        Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "shadow capture readback");
        std::vector<uint8_t> pixels(128 * 64 * 4);
        for (int y = 0; y < 64; ++y)
        {
            std::memcpy(pixels.data() + y * 128 * 4, static_cast<uint8_t*>(mapped.pData) + y * mapped.RowPitch, 128 * 4);
        }
        context->Unmap(staging.Get(), 0);
        auto result = CreateRef<Image>();
        Check(result->LoadFromRGBA8(IntVec2(128, 64), pixels), "shadow preview capture");
        return result;
    };
    Ref<Image> maskImage;
    if (preview)
    {
        maskImage = capture();
    }
    opaque = {receiverRequest, casterRequest};
    Check(draw().r < 0.01f, "switching materials and draw order preserves the pass shadow binding");
    casterRequest.m_modelToWorld = Matrix4x4::MakeTranslation3D(Vector3(0, 4, 0));
    opaque = {casterRequest, receiverRequest};
    Check(draw().r > 0.99f && ReadPixel(server, viewport.m_viewportOutputTexture, 77, 32).r < 0.01f,
        "next-frame caster movement clears old depth and moves the shadow");
    lightInstance.m_transform = Matrix4x4::MakeTranslation3D(Vector3(0, 2, 0));
    Check(draw().r > 0.99f && ReadPixel(server, viewport.m_viewportOutputTexture, 77, 32).r < 0.01f,
        "translated light uses matching generation and receiving transforms");
    lightInstance.m_transform = Matrix4x4(Vector3(-1, 0, 0), Vector3(0, -1, 0), Vector3(0, 0, 1), Vector3(40, 0, 0));
    Check(draw().r > 0.99f && ReadPixel(server, viewport.m_viewportOutputTexture, 77, 32).r > 0.99f,
        "reversing the light removes the blocker from the receiver-to-light path");
    lightInstance.m_transform = Matrix4x4::Identity;
    viewport.m_render3D.m_directionalLight = {};
    Check(draw().r > 0.99f, "missing main light disables previous shadow data");
    viewport.m_render3D.m_directionalLight = {&lightInstance, &light};
    casterRequest.m_modelToWorld = Matrix4x4::Identity;
    receiverRequest.m_material = tintedMaterial;
    opaque = {casterRequest, receiverRequest};
    Color shaded = draw();
    Color unshaded = ReadPixel(server, viewport.m_viewportOutputTexture, 80, 32);
    Check(std::abs(shaded.r - 0.1f) < 0.02f && std::abs(shaded.g - 0.2f) < 0.02f
        && std::abs(unshaded.r - 0.4f) < 0.02f && std::abs(unshaded.g - 0.8f) < 0.02f,
        "hard shadows attenuate direct light while preserving ambient and material tint");
    Ref<Image> litImage;
    if (preview)
    {
        litImage = capture();
    }
    auto& transparent = viewport.m_renderRequests[static_cast<size_t>(RenderRequestPass::Transparent)];
    opaque = {casterRequest};
    transparent = {receiverRequest};
    Check(std::abs(draw().g - 0.2f) < 0.02f, "transparent scene receivers bind the same main light shadow");
    transparent.clear();
    opaque = {receiverRequest};
    Check(std::abs(draw().g - 0.8f) < 0.02f, "receiver does not shadow itself with the configured bias");
    ViewportData other;
    server.ResizeViewport(&other, IntVec2(128, 64));
    other.m_render3D.m_camera = camera;
    other.m_renderRequests[static_cast<size_t>(RenderRequestPass::Opaque)] = {receiverRequest};
    server.RenderViewport(&other);
    Check(std::abs(ReadPixel(server, other.m_viewportOutputTexture, 64, 32).g - 0.2f) < 0.02f,
        "another viewport without a light keeps its independent ambient result");
    opaque = {casterRequest, receiverRequest};
    Check(std::abs(draw().g - 0.2f) < 0.02f, "returning to the first viewport restores its shadow constants and texture");
    RenderGraph graph;
    auto& invalid = graph.AddRasterPass("ShadowReadWriteConflict");
    invalid.SetDepthAttachment(viewport.m_render3D.m_mainLightShadowMap);
    invalid.SetTextureInput(RenderPassTextureSlot::MainLightShadow, viewport.m_render3D.m_mainLightShadowMap);
    Check(!server.ExecuteRenderGraph(&graph), "pass rejects sampling its own depth attachment");
    if (preview)
    {
        auto* root = static_cast<Viewport*>(app.GetEngine()->m_sceneSystem->GetSceneTree()->GetRoot());
        std::vector<Ref<TextureResource>> textures;
        std::vector<TextureRect*> samples;
        std::vector<Label*> labels;
        auto* panel = MemNew<Control>();
        root->AddNode(panel);
        int index = 0;
        for (auto const& captured : {maskImage, litImage})
        {
            auto texture = CreateRef<TextureResource>();
            texture->m_image = captured;
            Check(texture->InitGPUResources(), "shadow preview texture upload");
            textures.push_back(texture);
            auto* rect = MemNew<TextureRect>();
            rect->SetTexture(texture);
            rect->SetExpandMode(TextureRect::ExpandMode::IgnoreSize);
            rect->SetTextureFilter(TextureFilter::Nearest);
            rect->SetStretchMode(TextureRect::StretchMode::KeepAspectCentered);
            panel->AddNode(rect);
            samples.push_back(rect);
            auto* label = MemNew<Label>();
            label->SetText(index == 0 ? "Shadow visibility: 0 / 1" : "Hard shadow: ambient + direct light");
            label->SetFontSize(22);
            panel->AddNode(label);
            labels.push_back(label);
            ++index;
        }
        glfwSetWindowTitle(app.GetEngine()->m_windowSystem->GetGLFWWindow(), "Main Light Shadow Preview");
        while (!app.IsQuitting())
        {
            IntVec2 size = app.GetEngine()->m_windowSystem->GetClientDimensions();
            float width = std::max(128.f, (static_cast<float>(size.x) - 96.f) * 0.5f);
            float height = std::max(64.f, std::min(width * 0.5f, static_cast<float>(size.y) - 160.f));
            for (size_t sampleIndex = 0; sampleIndex < samples.size(); ++sampleIndex)
            {
                float x = 32.f + sampleIndex * (width + 32.f);
                samples[sampleIndex]->SetPosition(Vector2(x, 96.f));
                samples[sampleIndex]->UpdateSize(Vector2(width, height));
                labels[sampleIndex]->SetPosition(Vector2(x, 48.f));
                labels[sampleIndex]->UpdateSize(Vector2(width, 32.f));
            }
            app.RunFrame();
        }
    }
    server.DestroyViewportResources(&other);
    server.DestroyViewportResources(&viewport);
    server.CameraFree(camera);
    server.MaterialFree(maskMaterial);
    server.MaterialFree(litMaterial);
    server.MaterialFree(tintedMaterial);
    delete receiver;
    delete caster;
    std::printf("SHADOW_RECEIVING: PASS binary visibility, material changes, motion, ambient, transparent and viewport isolation\n");
}

void RenderServerVerification::VerifyRenderGraph(App& app)
{
    auto& server = *app.GetEngine()->m_renderServer;
    RID viewport = server.ViewportCreate();
    server.ViewportSetResolution(viewport, IntVec2(64, 64));
    server.ViewportSetActive(viewport, true);
    server.ViewportSetClearColor(viewport, Color::Blue);
    server.Render();
    server.ViewportSetActive(viewport, false);
    RID outputRID = server.ViewportGetTexture(viewport);

    ShaderConfig config;
    config.m_depthMode = DepthMode::DISABLED;
    config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
    auto copy = server.GetBuiltinShaderResource("GraphCopy", BuiltinShaders::PostProcessCopy, config);
    uint8_t redBytes[] = {255, 0, 0, 255};
    uint8_t greenBytes[] = {0, 255, 0, 255};
    RID red = server.CreateGPUTexture("GraphRed", IntVec2(1, 1), 4, redBytes);
    RID green = server.CreateGPUTexture("GraphGreen", IntVec2(1, 1), 4, greenBytes);
    RenderGraph graph;
    auto addCopy = [&](RID texture) -> RenderGraph::RasterPass&
    {
        auto& pass = graph.AddFullscreenPass("GraphCopy");
        pass.SetColorAttachment(0, outputRID);
        pass.DrawFullscreen(copy->GetShaderRID(), {{0, texture}});
        return pass;
    };

    // 1) Recording owns values, preserves ordering and leaves registered resources alive.
    for (int frame = 0; frame < 3; ++frame)
    {
        graph.Reset();
        addCopy(frame % 2 == 0 ? red : green);
        addCopy(frame % 2 == 0 ? green : red);
        Check(server.ExecuteRenderGraph(&graph), "server executes recorded passes in order");
        Color pixel = ReadPixel(server, outputRID, 20, 20);
        Check(frame % 2 == 0 ? pixel.g > 0.95f : pixel.r > 0.95f, "pass order determines the final pixel");
    }
    graph.Reset();
    std::vector<MaterialTextureBinding> inputs{{0, red}};
    auto& recorded = graph.AddFullscreenPass("CopiedInputs");
    recorded.SetColorAttachment(0, outputRID);
    recorded.DrawFullscreen(copy->GetShaderRID(), inputs);
    inputs[0].m_texture = RID::Invalid;
    Check(ReadPixel(server, outputRID, 20, 20).g > 0.95f, "recording does not execute draws");
    Check(server.ExecuteRenderGraph(&graph), "recording copies input bindings");
    Check(ReadPixel(server, outputRID, 20, 20).r > 0.95f, "copied bindings render correctly");
    std::string sparseSource(BuiltinShaders::PostProcessCopy);
    auto textureDeclaration = sparseSource.find("ColorTexture : register(t0)");
    Check(textureDeclaration != std::string::npos, "fullscreen sparse binding fixture");
    sparseSource.replace(textureDeclaration, std::string("ColorTexture : register(t0)").size(), "ColorTexture : register(t3)");
    auto sparseCopy = server.GetBuiltinShaderResource("GraphSparseCopy", sparseSource, config);
    Check(sparseCopy.IsValid(), "fullscreen sparse binding shader compiles");
    RenderGraph sparseGraph;
    auto& sparsePass = sparseGraph.AddFullscreenPass("FullscreenBindingIsolation");
    sparsePass.SetColorAttachment(0, outputRID);
    sparsePass.DrawFullscreen(sparseCopy->GetShaderRID(), {{3, red}});
    sparsePass.DrawFullscreen(sparseCopy->GetShaderRID(), {});
    Check(server.ExecuteRenderGraph(&sparseGraph) && ReadPixel(server, outputRID, 20, 20).r < 0.01f,
        "consecutive fullscreen draws clear omitted material texture inputs");
    server.EndFrame();
    server.BeginFrame();
    Check(server.ExecuteRenderGraph(&graph), "live RID resources remain usable across frame boundaries");
    Check(server.GetTextureData(red) != nullptr, "graph execution preserves resource ownership");

    // 2) Projections and request groups retain their values independently of viewport overrides.
    auto shader = server.GetBuiltinShaderResource("GraphRequests", BuiltinShaders::DefaultUnlit, config);
    MaterialData requestMaterial;
    requestMaterial.m_shader = shader->GetShaderRID();
    requestMaterial.m_tint = Color::Green;
    RID greenMaterial = server.MaterialCreateTransient(requestMaterial);
    requestMaterial.m_tint = Color::Red;
    RID redMaterial = server.MaterialCreateTransient(requestMaterial);
	Vertex vertices[] = {
		Vertex(Vector3(0.f, 0.f, 0.f), Color::White),
		Vertex(Vector3(64.f, 0.f, 0.f), Color::White),
		Vertex(Vector3(64.f, 64.f, 0.f), Color::White),
		Vertex(Vector3(0.f, 0.f, 0.f), Color::White),
		Vertex(Vector3(64.f, 64.f, 0.f), Color::White),
		Vertex(Vector3(0.f, 64.f, 0.f), Color::White),
	};
	VertexBuffer* buffer = server.CreateVertexBuffer(vertices, sizeof(vertices), sizeof(Vertex));
	CameraData camera;
	camera.m_mode = CameraMode::Orthographic;
	camera.m_size = 64.f;
	camera.m_nearZ = 0.f;
	camera.m_farZ = 1.f;
    Projection projection(camera, 1.f, true);
    graph.Reset();
    graph.SetProjection(projection);
    auto& objects = graph.AddRasterPass("DefaultView");
    objects.SetColorAttachment(0, outputRID, Color::Blue);
    camera.m_size = 128.f;
    graph.SetProjection(Projection(camera, 1.f, true));
    camera.m_size = 64.f;
    RenderRequest request;
    request.m_vertexBuffer = buffer;
    request.m_material = redMaterial;
    std::vector<RenderRequest> requests{request};
    objects.DrawRequests(requests);
    requests[0].m_material = greenMaterial;
    objects.DrawRequests(requests);
    requests.clear();
    Check(server.ExecuteRenderGraph(&graph), "projection and request groups are copied");
    Check(ReadPixel(server, outputRID, 20, 20).g > 0.95f
        && ReadPixel(server, outputRID, 44, 44).g > 0.95f, "request groups and the original projection retain their values");
    for (int order = 0; order < 2; ++order)
    {
        graph.Reset();
        graph.SetProjection(projection);
        auto& mixed = graph.AddRasterPass("MixedCommands");
        mixed.SetColorAttachment(0, outputRID, Color::Blue);
        request.m_material = redMaterial;
        if (order == 0)
        {
            mixed.DrawRequests({request});
            mixed.DrawFullscreen(copy->GetShaderRID(), {{0, green}});
        }
        else
        {
            mixed.DrawFullscreen(copy->GetShaderRID(), {{0, red}});
            request.m_material = greenMaterial;
            mixed.DrawRequests({request});
        }
        Check(server.ExecuteRenderGraph(&graph), "both command kinds execute in a single pass");
        Check(ReadPixel(server, outputRID, 20, 20).g > 0.95f, "mixed commands retain their recording order");
        if (order == 0)
        {
            mixed.DrawFullscreen(RID::Invalid, {{0, green}});
            mixed.DrawRequests({request});
        }
        else
        {
            request.m_material = RID::Invalid;
            mixed.DrawRequests({request});
            mixed.DrawFullscreen(copy->GetShaderRID(), {{0, red}});
        }
        Check(!server.ExecuteRenderGraph(&graph), "mixed commands report an invalid draw");
        Check(ReadPixel(server, outputRID, 20, 20).r > 0.95f, "the last mixed command determines the pixel");
    }
    request.m_material = redMaterial;
    graph.Reset();
    graph.SetProjection(projection);
    auto& custom = graph.AddRasterPass("CustomViewport");
    custom.SetViewport(IntVec2(32, 64));
    custom.SetColorAttachment(0, outputRID, Color::Blue);
    requests = {request, request};
    requests[0].m_material = RID::Invalid;
    custom.DrawRequests(requests);
    Check(!server.ExecuteRenderGraph(&graph), "invalid material fails only its request");
    Check(ReadPixel(server, outputRID, 20, 20).r > 0.95f
        && ReadPixel(server, outputRID, 44, 20).b > 0.95f, "copied custom viewport limits the later valid draw");
    auto& restoredViewport = graph.AddRasterPass("DefaultViewportAfterOverride");
    restoredViewport.SetColorAttachment(0, outputRID);
    request.m_material = greenMaterial;
    restoredViewport.DrawRequests({request});
    Check(!server.ExecuteRenderGraph(&graph), "later passes recover after a request failure");
    Check(ReadPixel(server, outputRID, 60, 44).g > 0.95f, "ordinary raster passes restore the full target after a custom viewport");
    request.m_material = redMaterial;

    graph.Reset();
    ViewportData::RenderRequestArray firstRequests;
    firstRequests[static_cast<size_t>(RenderRequestPass::UI)] = {request};
    RenderFrameData firstFrame;
    firstFrame.m_output = outputRID;
    firstFrame.m_renderRequests = &firstRequests;
    RenderPipeline firstPipeline;
    firstPipeline.AddFeature(MemNew<UIRenderFeature>());
    firstPipeline.Record(&graph, &firstFrame, projection);
    ViewportData::RenderRequestArray secondRequests;
    request.m_material = greenMaterial;
    secondRequests[static_cast<size_t>(RenderRequestPass::UI)] = {request};
    RenderFrameData secondFrame;
    secondFrame.m_output = outputRID;
    secondFrame.m_renderRequests = &secondRequests;
    RenderPipeline secondPipeline;
    secondPipeline.AddFeature(MemNew<UIRenderFeature>());
    camera.m_size = 128.f;
    secondPipeline.Record(&graph, &secondFrame, Projection(camera, 1.f, true));
    camera.m_size = 64.f;
    firstRequests = {};
    secondRequests = {};
    firstFrame = {};
    secondFrame = {};
    Check(server.ExecuteRenderGraph(&graph), "independent pipelines append records without retaining frame data");
    Check(ReadPixel(server, outputRID, 20, 20).g > 0.95f
        && ReadPixel(server, outputRID, 44, 44).r > 0.95f, "pipeline records preserve their own projections and execute in order");
    request.m_material = redMaterial;
    graph.Reset();
    auto& noView = graph.AddRasterPass("NoView");
    noView.SetColorAttachment(0, outputRID, Color::Blue);
    noView.SetViewport(IntVec2(64, 64));
    noView.DrawRequests({request});
    Check(server.ExecuteRenderGraph(&graph)
        && ReadPixel(server, outputRID, 44, 20).r > 0.95f
        && ReadPixel(server, outputRID, 20, 44).b > 0.95f,
        "reset restores identity projection instead of inheriting the previous view or rejecting geometry");
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    server.GetTextureData(outputRID)->m_texture->GetDevice(&device);
    auto depthData = std::make_unique<TextureData>();
    depthData->m_dimensions = IntVec2(64, 64);
    D3D11_TEXTURE2D_DESC depthDescription = {};
    depthDescription.Width = 64;
    depthDescription.Height = 64;
    depthDescription.MipLevels = 1;
    depthDescription.ArraySize = 1;
    depthDescription.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDescription.SampleDesc.Count = 1;
    depthDescription.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    Check(SUCCEEDED(device->CreateTexture2D(&depthDescription, nullptr, &depthData->m_texture))
        && SUCCEEDED(device->CreateDepthStencilView(depthData->m_texture, nullptr, &depthData->m_depthStencilView)),
        "create depth attachment fixture");
    RID depthRID = server.TextureRegister(depthData.release());
    config.m_depthMode = DepthMode::READ_WRITE_LESS_EQUAL;
    auto depthShader = server.GetBuiltinShaderResource("GraphDepthRequests", BuiltinShaders::DefaultUnlit, config);
    auto depthCopy = server.GetBuiltinShaderResource("GraphDepthCopy", BuiltinShaders::PostProcessCopy, config);
    requestMaterial.m_shader = depthShader->GetShaderRID();
    requestMaterial.m_tint = Color::Red;
    RID nearMaterial = server.MaterialCreateTransient(requestMaterial);
    requestMaterial.m_tint = Color::Green;
    RID farMaterial = server.MaterialCreateTransient(requestMaterial);
    RenderRequest nearRequest = request;
    nearRequest.m_material = nearMaterial;
    nearRequest.m_modelToWorld = Matrix4x4::MakeTranslation3D(Vector3(0, 0, 0.25f));
    RenderRequest farRequest = request;
    farRequest.m_material = farMaterial;
    farRequest.m_modelToWorld = Matrix4x4::MakeTranslation3D(Vector3(0, 0, 0.75f));
    for (int mode = 0; mode < 3; ++mode)
    {
        graph.Reset();
        auto& clear = graph.AddFullscreenPass("ClearDepthFixture");
        clear.SetColorAttachment(0, outputRID, Color::Blue);
        clear.SetDepthAttachment(depthRID, true);
        graph.SetProjection(projection);
        auto& nearPass = mode == 2 ? graph.AddFullscreenPass("ReadOnlyFullscreen")
            : graph.AddRasterPass("NearDepth");
        nearPass.SetColorAttachment(0, outputRID);
        nearPass.SetDepthAttachment(depthRID, false, mode != 0);
        if (mode == 2)
        {
            nearPass.DrawFullscreen(depthCopy->GetShaderRID(), {{0, red}});
        }
        else
        {
            nearPass.DrawRequests({nearRequest});
        }
        auto& farPass = graph.AddRasterPass("FarDepth");
        farPass.SetColorAttachment(0, outputRID);
        farPass.SetDepthAttachment(depthRID);
        farPass.DrawRequests({farRequest});
        Check(server.ExecuteRenderGraph(&graph), "depth clear and access declarations execute");
        Color depthPixel = ReadPixel(server, outputRID, 20, 20);
        Check(mode == 0 ? depthPixel.r > 0.95f : depthPixel.g > 0.95f,
            "read-only attachments suppress depth writes for both object and fullscreen draws");
    }
    graph.Reset();
    server.TextureFree(depthRID);
    config.m_depthMode = DepthMode::DISABLED;
    delete buffer;

    // 3) Failed draws and passes cannot reuse stale bindings, and later valid work recovers.
    auto& failures = addCopy(red);
    failures.DrawFullscreen(copy->GetShaderRID(), {{0, outputRID}});
    failures.DrawFullscreen(RID::Invalid, {{0, green}});
    failures.DrawFullscreen(copy->GetShaderRID(), {{0, green}});
    failures.DrawFullscreen(copy->GetShaderRID(), {{0, RID::Invalid}});
    failures.DrawFullscreen(copy->GetShaderRID(), {{PostProcessTextureSlot::MaxSamplerSlots, red}});
    failures.DrawFullscreen(copy->GetShaderRID(), {{0, red, SamplerMode::COUNT}});
    failures.DrawFullscreen(copy->GetShaderRID(), {{0, red, static_cast<SamplerMode>(-1)}});
    Check(!server.ExecuteRenderGraph(&graph), "invalid shader, texture, slot, sampler and input/output conflict fail locally");
    Check(ReadPixel(server, outputRID, 20, 20).g > 0.95f, "failed draws never reuse previous bindings");
    graph.Reset();
    auto& invalidTarget = graph.AddFullscreenPass("InvalidTarget");
    invalidTarget.SetColorAttachment(0, RID::Invalid);
    invalidTarget.DrawFullscreen(copy->GetShaderRID(), {{0, red}});
    addCopy(red).SetViewport(IntVec2(0, 64));
    addCopy(red).SetViewport(IntVec2(64, 64), IntVec2(1, 0));
    addCopy(green);
    Check(!server.ExecuteRenderGraph(&graph), "invalid output and viewport bounds skip their passes");
    Check(ReadPixel(server, outputRID, 20, 20).g > 0.95f, "later valid pass executes after skipped passes");

    // 4) Pass references survive additions, and fullscreen coverage follows each output size.
    RID smallTarget = server.CreateRenderTargetTexture("GraphSmall", IntVec2(32, 16));
    graph.Reset();
    auto& first = addCopy(red);
    auto& smallPass = graph.AddFullscreenPass("SmallOutput");
    smallPass.SetColorAttachment(0, smallTarget);
    smallPass.DrawFullscreen(copy->GetShaderRID(), {{0, red}});
    first.DrawFullscreen(copy->GetShaderRID(), {{0, green}});
    Check(server.ExecuteRenderGraph(&graph), "adding passes preserves references and derives independent target sizes");
    Check(ReadPixel(server, outputRID, 63, 63).g > 0.95f
        && ReadPixel(server, smallTarget, 31, 15).r > 0.95f, "each fullscreen draw covers its own output");
    graph.Reset();
    auto& mismatch = addCopy(red);
    mismatch.SetColorAttachment(1, smallTarget);
    Check(!server.ExecuteRenderGraph(&graph), "mismatched attachment dimensions are rejected");
    server.TextureFree(smallTarget);
    graph.Reset();
    addCopy(red);
    server.TextureFree(red);
    Check(!server.ExecuteRenderGraph(&graph), "released input RID is rejected at execution");
    Check(ReadPixel(server, outputRID, 20, 20).g > 0.95f, "released input does not reuse previous bindings");
    graph.Reset();
    addCopy(green);
    server.ViewportFree(viewport);
    Check(!server.ExecuteRenderGraph(&graph), "released output RID skips its pass");
    graph.Reset();
    Check(server.ExecuteRenderGraph(&graph), "reset releases records and empty graph succeeds");
    Check(!server.ExecuteRenderGraph(nullptr), "null graph fails safely");

    // 5) Pipeline lifetime no longer owns the server's default resources.
    RID defaultShader = server.GetDefaultUnlitShaderResource()->GetShaderRID();
    {
        RenderPipeline pipeline;
    }
    Check(server.GetShaderData(defaultShader) != nullptr && server.GetDefaultMaterialResource().IsValid(),
        "pipeline destruction preserves default shader and material");
    Check(server.GetBuiltinShaderResource("GraphCopy", BuiltinShaders::PostProcessCopy, config).Get() == copy.Get(),
        "server storage reuses the builtin shader cache");
    server.TextureFree(green);
    std::printf("RENDER_GRAPH: PASS copied projections and requests, attachments, ordering, RID lifetime and local recovery\n");
}

void RenderServerVerification::VerifyDebugGizmos(App& app)
{
    auto& server = *app.GetEngine()->m_renderServer;
    auto& debug = *app.GetEngine()->m_debugGizmos;
    debug.Clear();
    RID viewport = server.ViewportCreate();
    RID otherViewport = server.ViewportCreate();
    RID scenario = server.ScenarioCreate();
    RID otherScenario = server.ScenarioCreate();
    RID camera = server.CameraCreate();
    server.CameraSetOrthographic(camera, 2.f, 0.f, 1.f);
    server.CameraSetTransform(camera, Matrix4x4(
        Vector3(0, 0, 1), Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(1, 1, 0)));
    for (RID target : {viewport, otherViewport})
    {
        server.ViewportSetResolution(target, IntVec2(64, 64));
        server.ViewportSetActive(target, true);
        server.ViewportSetCamera(target, camera);
        server.ViewportSetClearColor(target, Color::Blue);
    }

    server.ViewportSetScenario(viewport, scenario);
    server.ViewportSetScenario(otherViewport, otherScenario);
    auto draw = [&]()
    {
        debug.PrepareRenderData();
        server.Render();
        return ReadPixel(server, server.ViewportGetTexture(viewport), 32, 32);
    };
    auto countColor = [&](RID target, int minY, int maxY, bool green)
    {
        using Microsoft::WRL::ComPtr;
        ComPtr<ID3D11Resource> resource;
        server.GetTextureData(server.ViewportGetTexture(target))->GetShaderResourceView()->GetResource(&resource);
        ComPtr<ID3D11Texture2D> source;
        Check(SUCCEEDED(resource.As(&source)), "debug readback texture");
        D3D11_TEXTURE2D_DESC desc;
        source->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Device> device;
        source->GetDevice(&device);
        ComPtr<ID3D11DeviceContext> context;
        device->GetImmediateContext(&context);
        ComPtr<ID3D11Texture2D> staging;
        Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "debug staging texture");
        context->CopyResource(staging.Get(), source.Get());
        D3D11_MAPPED_SUBRESOURCE mapped;
        Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "debug map pixels");
        int count = 0;
        for (int y = minY; y < maxY; ++y)
        {
            auto* row = static_cast<unsigned char*>(mapped.pData) + mapped.RowPitch * y;
            for (int x = 0; x < 64; ++x)
            {
                if (row[x * 4 + (green ? 1 : 0)] > 180)
                {
                    ++count;
                }
            }
        }

        context->Unmap(staging.Get(), 0);
        return count;
    };
    AABB3 const bounds(Vector3(0.25f, 0.25f, 0.5f), Vector3(1.75f, 1.75f, 0.6f));
    debug.AddWorldAABB(scenario, bounds, -1.f, Color::Green, Color::Green, DebugRenderMode::ALWAYS);
    Check(draw().g > 0.95f, "debug geometry enters the ordinary scenario draw path");
    Check(ReadPixel(server, server.ViewportGetTexture(otherViewport), 32, 32).b > 0.95f,
        "debug geometry stays in its target scenario");
    server.ViewportSetScenario(otherViewport, scenario);
    draw();
    Check(ReadPixel(server, server.ViewportGetTexture(otherViewport), 32, 32).g > 0.95f,
        "two cameras viewing one scenario share its debug geometry");
    server.ViewportSetScenario(otherViewport, otherScenario);
    debug.SetHidden();
    Check(draw().b > 0.95f, "hiding debug instances changes ordinary visibility");
    debug.SetVisible();
    Check(draw().g > 0.95f, "showing debug instances restores geometry");
    debug.ClearScenario(otherScenario);
    Check(draw().g > 0.95f, "clearing a different scenario preserves debug geometry");
    debug.ClearScenario(scenario);
    Check(draw().b > 0.95f, "clearing a scenario removes its geometry");

    debug.AddWorldSphere(scenario, Vector3(1.f, 1.f, 0.5f), 0.6f, -1.f, Color::Green, Color::Green);
    draw();
    int const solidPixels = countColor(viewport, 0, 64, true);
    debug.Clear();
    debug.AddWorldWireSphere(scenario, Vector3(1.f, 1.f, 0.5f), 0.6f, -1.f, Color::Green, Color::Green);
    draw();
    int const wirePixels = countColor(viewport, 0, 64, true);
    Check(wirePixels > 0 && wirePixels < solidPixels, "wire sphere preserves wireframe rasterization");
    debug.Clear();

    auto surface = CreateRef<SurfaceTool>();
    for (Vector3 position : {Vector3(0.f, 0.f, 0.25f), Vector3(0.f, 2.f, 0.25f),
        Vector3(2.f, 2.f, 0.25f), Vector3(2.f, 0.f, 0.25f)})
    {
        surface->AddVertex(position);
    }
    for (uint32_t index : {0, 1, 2, 0, 2, 3})
    {
        surface->AddIndex(index);
    }
    auto occluder = surface->CreateMeshResource();
    auto material = CreateRef<ShaderMaterial>();
    ShaderConfig config;
    config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
    material->SetShaderResource(server.GetBuiltinShaderResource("DebugOccluder", BuiltinShaders::DefaultUnlit, config));
    material->SetShaderParameter("tint", Color::Red);
    occluder->SetMaterial(material);
    RID instance = server.Instance3DCreate();
    server.Instance3DSetBase(instance, occluder->GetMeshRID());
    server.Instance3DSetScenario(instance, scenario);
    for (DebugRenderMode mode : {DebugRenderMode::USE_DEPTH, DebugRenderMode::ALWAYS, DebugRenderMode::X_RAY})
    {
        debug.AddWorldAABB(scenario, bounds, -1.f, Color::Green, Color::Green, mode);
        Color const pixel = draw();
        if (mode == DebugRenderMode::USE_DEPTH)
        {
            Check(pixel.r > 0.95f && pixel.g < 0.05f, "depth-tested debug shape is occluded");
        }
        else if (mode == DebugRenderMode::ALWAYS)
        {
            Check(pixel.g > 0.95f, "always-visible debug shape ignores occluders");
        }
        else
        {
            Check(pixel.g > 0.2f && pixel.r > 0.1f, "x-ray debug shape blends weak color through occluders");
        }

        debug.Clear();
    }
    server.Instance3DFree(instance);
    debug.AddWorldAABB(scenario, bounds, 0.f, Color::Green, Color::Green);
    Check(draw().g > 0.95f, "zero-duration shape renders in the submitting frame");
    debug.EndFrame(0.f);
    Check(draw().b > 0.95f, "zero-duration shape expires at frame end");
    debug.AddWorldAABB(scenario, bounds, 2.f, Color::Red, Color::Green);
    draw();
    draw();
    Check(draw().r > 0.95f, "rendering multiple viewports does not advance debug lifetimes");
    debug.EndFrame(1.f);
    Color const faded = draw();
    Check(std::abs(faded.r - 0.5f) < 0.04f && std::abs(faded.g - 0.5f) < 0.04f,
        "debug color interpolates without rebuilding geometry");
    debug.SetHidden();
    debug.EndFrame(1.f);
    debug.SetVisible();
    Check(draw().b > 0.95f, "hidden debug shapes still expire");
    debug.AddWorldAABB(scenario, bounds, -1.f, Color::Green, Color::Green);
    debug.EndFrame(100.f);
    Check(draw().g > 0.95f, "negative duration persists across frame updates");
    debug.Clear();

    debug.AddScreenText(viewport, "Ming", AABB2(Vector2(32.f, 32.f), Vector2(64.f, 64.f)),
        24.f, Vector2(1.f, 1.f), -1.f, Color::Green, Color::Green);
    draw();
    Check(countColor(viewport, 32, 64, true) > 0 && countColor(viewport, 0, 32, true) == 0,
        "screen text is visible inside its aligned shrink-to-fit box");
    Check(countColor(otherViewport, 0, 64, true) == 0, "screen text stays in its target viewport");
    debug.ClearViewport(otherViewport);
    draw();
    Check(countColor(viewport, 32, 64, true) > 0, "clearing a different viewport preserves screen text");
    debug.ClearViewport(viewport);
    draw();
    Check(countColor(viewport, 0, 64, true) == 0, "clearing a viewport removes its canvas items");
    debug.AddMessage(viewport, "M", -1.f, Color::Red, Color::Red);
    debug.AddMessage(viewport, "M", 1.f, Color::Green, Color::Green);
    draw();
    Check(countColor(viewport, 0, 24, true) > 0 && countColor(viewport, 26, 50, false) > 0,
        "new debug messages appear above older messages");
    debug.EndFrame(1.f);
    draw();
    Check(countColor(viewport, 0, 24, false) > 0 && countColor(viewport, 26, 50, false) == 0,
        "message expiry repacks older messages to the top");
    debug.Clear();

    Matrix4x4 const textTransform(Vector3(0.f, 0.f, 1.f), Vector3(1.f, 0.f, 0.f),
        Vector3(0.f, 1.f, 0.f), Vector3(1.f, 1.f, 0.5f));
    debug.AddWorldText(scenario, "Ming", textTransform, 0.5f, Vector2(0.5f, 0.5f), -1.f,
        Color::Green, Color::Green);
    draw();
    Check(countColor(viewport, 0, 64, true) > 0 && countColor(otherViewport, 0, 64, true) == 0,
        "world text uses textured meshes in its target scenario");
    debug.Clear();
    debug.AddWorldAABB(RID::Invalid, bounds, -1.f);
    debug.AddMessage(RID::Invalid, "ignored", -1.f);
    Check(draw().b > 0.95f, "invalid debug targets do not render");

    struct CapsuleDebugProbe : CapsuleCollider3D
    {
        using CapsuleCollider3D::RenderDebug;
    };
    struct CylinderDebugProbe : CylinderZCollider3D
    {
        using CylinderZCollider3D::RenderDebug;
    };
    auto* sceneTree = app.GetEngine()->m_sceneSystem->GetSceneTree();
    auto* rootViewport = static_cast<Viewport*>(sceneTree->GetRoot());
    server.ViewportSetScenario(otherViewport, rootViewport->GetScenarioRID());
    auto* capsule = MemNew<CapsuleDebugProbe>();
    capsule->m_localStart = Vector3(0.7f, 0.7f, 0.5f);
    capsule->m_localEnd = Vector3(0.7f, 1.3f, 0.5f);
    capsule->m_radius = 0.25f;
    rootViewport->AddNode(capsule);
    capsule->RenderDebug();
    draw();
    Check(countColor(otherViewport, 0, 64, false) > 0,
        "capsule debug caller submits to its own viewport scenario");
    debug.ClearScenario(rootViewport->GetScenarioRID());
    auto* cylinder = MemNew<CylinderDebugProbe>();
    cylinder->m_localStartXY = Vector2(1.3f, 1.f);
    cylinder->m_localZRange = FloatRange(0.3f, 0.7f);
    cylinder->m_radius = 0.3f;
    rootViewport->AddNode(cylinder);
    cylinder->RenderDebug();
    draw();
    Check(countColor(otherViewport, 0, 64, true) > 0,
        "cylinder debug caller submits to its own viewport scenario");
    debug.EndFrame(0.f);
    draw();
    Check(countColor(otherViewport, 0, 64, true) == 0,
        "collider debug submissions expire after their frame");
    capsule->QueueFree();
    cylinder->QueueFree();
    sceneTree->FlushPendingNode();
    server.ViewportSetScenario(otherViewport, otherScenario);

    auto* temporary = MemNew<Viewport>();
    RID const temporaryTexture = server.ViewportGetTexture(temporary->GetViewportRID());
    debug.AddWorldAABB(temporary->GetScenarioRID(), bounds, -1.f);
    debug.AddMessage(temporary->GetViewportRID(), "cleanup", -1.f);
    debug.PrepareRenderData();
    MemDelete(temporary);
    Check(server.GetTextureData(temporaryTexture) == nullptr, "viewport destruction releases its debug targets safely");
    debug.PrepareRenderData();
    debug.ClearScenario(scenario);
    debug.ClearViewport(viewport);
    server.ViewportFree(viewport);
    server.ViewportFree(otherViewport);
    server.ScenarioFree(scenario);
    server.ScenarioFree(otherScenario);
    server.CameraFree(camera);
    std::printf("DEBUG_GIZMOS: PASS scenario and canvas rendering, depth, lifetime, text and target cleanup\n");
}

void RenderServerVerification::VerifyPipelineAndPostProcess(App& app)
{
    auto& server = *app.GetEngine()->m_renderServer;
    RID viewport = server.ViewportCreate();
    RID camera = server.CameraCreate();
    RID scenario = server.ScenarioCreate();
    server.ViewportSetResolution(viewport, IntVec2(64, 64));
    server.ViewportSetActive(viewport, true);
    server.CameraSetOrthographic(camera, 2.f, 0.f, 1.f);
    server.CameraSetTransform(camera, Matrix4x4(
        Vector3(0, 0, 1), Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(1, 1, 0)));
    server.ViewportSetCamera(viewport, camera);
    server.ViewportSetScenario(viewport, scenario);
    server.ViewportSetClearColor(viewport, Color::Blue);
    auto makeMesh = [](float depth, bool reversed)
    {
        auto surface = CreateRef<SurfaceTool>();
        surface->AddVertex(Vector3(0.25f, 0.25f, depth));
        surface->AddVertex(Vector3(0.25f, 1.75f, depth));
        surface->AddVertex(Vector3(1.75f, 1.75f, depth));
        surface->AddVertex(Vector3(1.75f, 0.25f, depth));
        for (uint32_t index : {0, 1, 2, 0, 2, 3})
        {
            surface->AddIndex(reversed ? 3 - index : index);
        }
        return surface->CreateMeshResource();
    };
    auto front = makeMesh(0.25f, false);
    auto back = makeMesh(0.75f, false);
    auto reversed = makeMesh(0.25f, true);
    auto red = CreateRef<ShaderMaterial>();
    auto green = CreateRef<ShaderMaterial>();
    auto select = [&](Ref<ShaderMaterial> const& material, char const* modes, Color color)
    {
        MShaderParseResult parsed;
        std::string error;
        Check(MShaderParser::Parse(std::string("shader_type spatial; render_mode ") + modes + ";", "Pipeline.mshader", parsed, error), "parse pipeline fixture");
        material->SetShaderResource(server.GetBuiltinShaderResource("PipelineFixture", BuiltinShaders::DefaultUnlit, parsed.m_config));
        Check(material->SetShaderParameter("tint", color), "set pipeline fixture tint");
    };
    front->SetMaterial(red);
    reversed->SetMaterial(red);
    back->SetMaterial(green);
    RID first = server.Instance3DCreate();
    RID second = server.Instance3DCreate();
    server.Instance3DSetBase(first, front->GetMeshRID());
    server.Instance3DSetBase(second, back->GetMeshRID());
    server.Instance3DSetScenario(first, scenario);
    server.Instance3DSetScenario(second, scenario);
    server.Instance3DSetRenderPriority(first, 0);
    server.Instance3DSetRenderPriority(second, 1);
    server.Instance3DSetVisible(second, false);
    auto draw = [&]()
    {
        app.GetEngine()->m_debugGizmos->PrepareRenderData();
        server.Render();
        return ReadPixel(server, server.ViewportGetTexture(viewport));
    };
    select(red, "blend_opaque,depth_disabled,cull_disabled", Color(1, 0, 0, 0.5f));
    auto pixel = draw();
    Check(pixel.r > 0.95f && pixel.b < 0.05f, "opaque shader replaces destination color");
    select(red, "blend_alpha,depth_disabled,cull_disabled", Color(1, 0, 0, 0.5f));
    pixel = draw();
    Check(std::abs(pixel.r - 0.5f) < 0.03f && std::abs(pixel.b - 0.5f) < 0.03f, "alpha shader blends source and destination");
    select(red, "blend_additive,depth_disabled,cull_disabled", Color(1, 0, 0, 0.5f));
    pixel = draw();
    Check(std::abs(pixel.r - 0.5f) < 0.03f && pixel.b > 0.95f, "additive shader keeps destination color");

    server.Instance3DSetVisible(second, true);
    select(red, "depth_read_write_less_equal,cull_disabled", Color::Red);
    for (auto mode : {"depth_disabled", "depth_read_only_always", "depth_read_only_less_equal", "depth_read_write_less_equal"})
    {
        select(green, (std::string(mode) + ",cull_disabled").c_str(), Color::Green);
        pixel = draw();
        bool bypass = std::string(mode) == "depth_disabled" || std::string(mode) == "depth_read_only_always";
        Check(bypass ? pixel.g > 0.95f : pixel.r > 0.95f, "shader depth test controls occluded geometry");
    }
    select(green, "depth_read_write_less_equal,cull_disabled", Color::Green);
    for (auto mode : {"depth_disabled", "depth_read_only_always", "depth_read_only_less_equal", "depth_read_write_less_equal"})
    {
        select(red, (std::string(mode) + ",cull_disabled").c_str(), Color::Red);
        pixel = draw();
        Check(std::string(mode) == "depth_read_write_less_equal" ? pixel.r > 0.95f : pixel.g > 0.95f,
            "only depth writing prevents the later farther draw");
    }
    server.Instance3DSetVisible(second, false);
    select(red, "depth_disabled,cull_back", Color::Red);
    bool winding = draw().r > 0.95f;
    server.Instance3DSetBase(first, reversed->GetMeshRID());
    Check((draw().r > 0.95f) != winding, "backface culling rejects the opposite winding");
    select(red, "depth_disabled,cull_disabled", Color::Red);
    Check(draw().r > 0.95f, "disabled culling draws the reversed face");
    select(red, "depth_disabled,cull_disabled,wireframe", Color::Red);
    Check(draw().b > 0.95f, "wireframe leaves triangle interiors unfilled");
    select(red, "depth_disabled,cull_disabled,solid", Color::Red);

    ShaderConfig config;
    config.m_depthMode = DepthMode::READ_ONLY_ALWAYS;
    config.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
    std::string greenSource(BuiltinShaders::PostProcessCopy);
    greenSource.replace(greenSource.find("return textureColor;"), std::string("return textureColor;").size(), "return float4(0,1,0,1);");
    auto solid = server.GetBuiltinShaderResource("PostProcessGreenFixture", greenSource, config);
    auto copy = server.GetBuiltinShaderResource("PostProcessFixture", BuiltinShaders::PostProcessCopy, config);
    PostProcessChain chain;
    chain.AddPass(PostProcessPass("Single", solid));
    server.ViewportSetPostProcessChain(viewport, chain);
    Check(draw().r > 0.95f, "configured postprocess pass is bypassed and preserves scene color");
    RID custom = server.CreateRenderTargetTexture("CustomFixture", IntVec2(64, 64));
    std::string customSource(BuiltinShaders::PostProcessCopy);
    customSource.insert(customSource.find("struct VS_INPUT"), "Texture2D CustomTexture : register(t8);\nSamplerState CustomSampler : register(s8);\n");
    customSource.replace(customSource.find("return textureColor;"), std::string("return textureColor;").size(), "return CustomTexture.Sample(CustomSampler,input.uv);");
    auto customShader = server.GetBuiltinShaderResource("PostProcessCustomFixture", customSource, config);
    chain = PostProcessChain();
    chain.RegisterCustomTexture("Intermediate", custom);
    PostProcessPass output("CustomOutput", solid);
    output.m_customOutput = OutputTextureRef("Intermediate");
    chain.AddPass(output);
    PostProcessPass input("CustomInput", customShader);
    input.m_customInputs.emplace_back("Intermediate", 8);
    chain.AddPass(input);
    chain.AddPass(PostProcessPass("PingPong", copy));
    server.ViewportSetPostProcessChain(viewport, chain);
    Check(draw().r > 0.95f, "custom postprocess inputs and outputs stay inactive while bypassed");
    server.TextureFree(custom);
    Check(draw().r > 0.95f, "released custom textures remain unused while postprocess is bypassed");
    server.ViewportSetPostProcessChain(viewport, PostProcessChain());
    Check(draw().r > 0.95f, "clearing the postprocess configuration preserves scene color");
    RID overlayLayer = server.CanvasLayerCreate();
    RID overlayItem = server.CanvasItemCreate();
    server.CanvasLayerSetViewport(overlayLayer, viewport);
    server.CanvasItemSetViewport(overlayItem, viewport);
    server.CanvasLayerAddChild(overlayLayer, overlayItem);
    server.CanvasItemAddRect(overlayItem, AABB2(Vector2::Zero, Vector2(32, 64)), Color::Green);
    Check(draw().g > 0.95f, "2D overlay is composed after the original 3D scene color");
    Check(ReadPixel(server, server.ViewportGetTexture(viewport), 44, 32).r > 0.95f,
        "3D color remains visible outside the 2D overlay");
    server.ViewportFreeCamera(viewport, camera);
    Check(draw().g > 0.95f, "2D still renders when the viewport has no camera");
    Check(ReadPixel(server, server.ViewportGetTexture(viewport), 44, 32).b > 0.95f,
        "removing the camera clears the previous 3D image");
    server.ViewportSetCamera(viewport, camera);

    RID independent = server.ViewportCreate();
    RID independentCamera = server.CameraCreate();
    server.CameraSetOrthographic(independentCamera, 4.f, 0.f, 1.f);
    server.CameraSetTransform(independentCamera, Matrix4x4(
        Vector3(0, 0, 1), Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(8, 2, 0)));
    server.ViewportSetResolution(independent, IntVec2(96, 48));
    server.ViewportSetActive(independent, true);
    server.ViewportSetCamera(independent, independentCamera);
    server.ViewportSetScenario(independent, scenario);
    server.ViewportSetClearColor(independent, Color::Blue);
    RID independentLayer = server.CanvasLayerCreate();
    RID independentItem = server.CanvasItemCreate();
    server.CanvasLayerSetViewport(independentLayer, independent);
    server.CanvasItemSetViewport(independentItem, independent);
    server.CanvasLayerAddChild(independentLayer, independentItem);
    server.CanvasItemAddRect(independentItem, AABB2(Vector2::Zero, Vector2(16, 48)), Color::Green);
    draw();
    Check(ReadPixel(server, server.ViewportGetTexture(independent), 12, 24).g > 0.95f
        && ReadPixel(server, server.ViewportGetTexture(independent), 44, 24).b > 0.95f
        && ReadPixel(server, server.ViewportGetTexture(viewport), 44, 32).r > 0.95f,
        "different viewport sizes and world cameras keep canvas and scene projections independent");
    server.ViewportSetResolution(independent, IntVec2(128, 80));
    draw();
    Check(ReadPixel(server, server.ViewportGetTexture(independent), 12, 24).g > 0.95f
        && ReadPixel(server, server.ViewportGetTexture(independent), 80, 24).b > 0.95f,
        "resizing one viewport preserves canvas pixel coordinates and its world camera");
    server.CanvasItemFree(independentItem);
    server.CanvasLayerFree(independentLayer);
    server.ViewportFree(independent);
    server.CameraFree(independentCamera);

    RID destination = server.ViewportCreate();
    server.ViewportSetResolution(destination, IntVec2(64, 64));
    server.ViewportSetActive(destination, true);
    RID destinationLayer = server.CanvasLayerCreate();
    RID destinationItem = server.CanvasItemCreate();
    server.CanvasLayerSetViewport(destinationLayer, destination);
    server.CanvasItemSetViewport(destinationItem, destination);
    server.CanvasLayerAddChild(destinationLayer, destinationItem);
    server.CanvasItemAddViewportRect(destinationItem, viewport, Rect2{Vector2::Zero, Vector2(64, 64)});
    draw();
    Check(ReadPixel(server, server.ViewportGetTexture(destination)).g > 0.95f
        && ReadPixel(server, server.ViewportGetTexture(destination), 44, 32).r > 0.95f,
        "embedded viewport samples the completed 3D and 2D composition");
    server.CanvasItemFree(destinationItem);
    server.CanvasLayerFree(destinationLayer);
    server.ViewportFree(destination);
    server.CanvasItemFree(overlayItem);
    server.CanvasLayerFree(overlayLayer);
    Check(draw().r > 0.95f, "freeing the overlay restores the original scene color");

    app.GetEngine()->m_debugGizmos->AddWorldAABB(scenario, AABB3(Vector3(0.25f, 0.25f, 0.1f), Vector3(1.75f, 1.75f, 0.2f)),
        -1.f, Color::Green, Color::Green, DebugRenderMode::ALWAYS);
    Check(draw().g > 0.95f, "world gizmos use the shared server upload and 3D draw path");
    app.GetEngine()->m_debugGizmos->Clear();
    Check(draw().r > 0.95f, "clearing world gizmos releases their geometry and restores scene color");

    server.Instance3DSetRenderPass(first, RenderRequestPass::Skybox);
    Check(draw().b > 0.95f, "unregistered legacy skybox queue leaves the scene clear color");
    select(green, "depth_disabled,cull_disabled", Color::Green);
    server.Instance3DSetVisible(second, true);
    Check(draw().g > 0.95f, "opaque pass renders independently of the unregistered skybox queue");
    server.Instance3DSetRenderPass(first, RenderRequestPass::Transparent);
    select(red, "blend_alpha,depth_disabled,cull_disabled", Color::Red);
    Check(draw().r > 0.95f, "transparent pass executes after opaque scene color");
    select(red, "blend_alpha,depth_disabled,cull_disabled", Color(1, 0, 0, 0.5f));
    pixel = draw();
    Check(std::abs(pixel.r - 0.5f) < 0.03f && std::abs(pixel.g - 0.5f) < 0.03f,
        "transparent pass blends with opaque scene color");
    select(red, "blend_alpha,depth_disabled,cull_disabled", Color(1, 0, 0, 0));
    Check(draw().g > 0.95f, "zero alpha preserves the opaque scene behind transparent geometry");

    select(red, "blend_alpha,depth_disabled,cull_disabled", Color::Red);
    server.Instance3DSetRenderPass(second, RenderRequestPass::Transparent);
    Check(draw().g > 0.95f, "higher transparent priority draws last");
    server.Instance3DSetRenderPriority(first, 2);
    Check(draw().r > 0.95f, "changing transparent priority reverses overlapping draw order");
    server.Instance3DSetRenderPriority(first, 0);
    select(green, "blend_alpha,depth_read_only_less_equal,cull_disabled", Color::Green);
    Check(draw().g > 0.95f, "depth-disabled transparent geometry does not write depth");

    server.Instance3DSetRenderPass(first, RenderRequestPass::Opaque);
    select(red, "depth_read_write_less_equal,cull_disabled", Color::Red);
    Check(draw().r > 0.95f, "transparent geometry with depth testing is occluded by opaque depth");
    select(green, "blend_alpha,depth_disabled,cull_disabled", Color::Green);
    Check(draw().g > 0.95f, "depth-disabled transparent geometry covers a nearer opaque object");
    RID transparentOverlayLayer = server.CanvasLayerCreate();
    RID transparentOverlayItem = server.CanvasItemCreate();
    server.CanvasLayerSetViewport(transparentOverlayLayer, viewport);
    server.CanvasItemSetViewport(transparentOverlayItem, viewport);
    server.CanvasLayerAddChild(transparentOverlayLayer, transparentOverlayItem);
    server.CanvasItemAddRect(transparentOverlayItem, AABB2(Vector2::Zero, Vector2(32, 64)), Color::Blue);
    Check(draw().b > 0.95f, "2D draws after the completed transparent scene color");
    Check(ReadPixel(server, server.ViewportGetTexture(viewport), 44, 32).g > 0.95f,
        "transparent scene color survives copying outside the 2D overlay");
    server.CanvasItemFree(transparentOverlayItem);
    server.CanvasLayerFree(transparentOverlayLayer);
    server.Instance3DSetRenderPass(second, RenderRequestPass::Opaque);
    server.Instance3DSetVisible(second, false);

    auto originalShader = red->GetShaderResource();
    std::string lightSource = BuiltinShaders::BuildSurfaceShaderSource(
        "void vertex(inout VertexContext v) {}\n"
        "void fragment(inout FragmentContext f) { f.color = float4("
        "directionalLight.Color * directionalLight.Intensity + float3(0, NumPointLights * 0.25, NumSpotLights * 0.25), 1); }\n",
        "ViewportLights.hlsl");
    std::string lightOutput = "output.color = float4(f.color.rgb * lighting.diffuse + lighting.specular, f.color.a);";
    lightSource.replace(lightSource.find(lightOutput), lightOutput.size(), "output.color = f.color;");
    ShaderConfig lightConfig;
    lightConfig.m_depthMode = DepthMode::DISABLED;
    lightConfig.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
    auto lightShader = server.GetBuiltinShaderResource("ViewportLightsFixture", lightSource, lightConfig);
    Check(lightShader.IsValid(), "viewport light fixture compiles");
    red->SetShaderResource(lightShader);
    RID lightViewport = server.ViewportCreate();
    RID lightScenario = server.ScenarioCreate();
    server.ViewportSetResolution(lightViewport, IntVec2(64, 64));
    server.ViewportSetActive(lightViewport, true);
    server.ViewportSetCamera(lightViewport, camera);
    server.ViewportSetScenario(lightViewport, lightScenario);
    RID lightMesh = server.Instance3DCreate();
    server.Instance3DSetBase(lightMesh, front->GetMeshRID());
    server.Instance3DSetScenario(lightMesh, lightScenario);
    std::vector<RID> lights;
    std::vector<RID> lightInstances;
    for (LightType type : {LightType::Directional, LightType::Omni, LightType::Spot, LightType::Directional})
    {
        RID light = server.LightCreate(type);
        RID instance = server.Instance3DCreate();
        server.LightSetColor(light, lights.size() == 3 ? Color::Green : Color::Red);
        server.LightSetIntensity(light, 1.f);
        server.Instance3DSetBase(instance, light);
        server.Instance3DSetScenario(instance, lights.size() == 3 ? lightScenario : scenario);
        lights.push_back(light);
        lightInstances.push_back(instance);
    }
    RID otherCamera = server.CameraCreate();
    server.CameraSetOrthographic(otherCamera, 4.f, 0.f, 1.f);
    server.CameraSetTransform(otherCamera, Matrix4x4(
        Vector3(0, 0, 1), Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(4, 2, 0)));
    server.ViewportSetCamera(lightViewport, otherCamera);
    server.ViewportSetResolution(lightViewport, IntVec2(32, 16));
    for (int frame = 0; frame < 2; ++frame)
    {
        pixel = draw();
        RID otherOutput = server.ViewportGetTexture(lightViewport);
        Check(ReadPixel(server, otherOutput, 4, 12).g > 0.95f
            && ReadPixel(server, otherOutput, 16, 8).g < 0.5f,
            "different viewport size and camera projection do not leak into another view");
        Check(ReadPixel(server, server.ViewportGetTexture(viewport), 44, 32).r > 0.95f,
            "the first viewport retains its own projection and resolution");
    }
    server.ViewportSetResolution(lightViewport, IntVec2(48, 24));
    draw();
    Check(server.GetTextureData(server.ViewportGetTexture(lightViewport))->GetDimensions() == IntVec2(48, 24)
        && ReadPixel(server, server.ViewportGetTexture(lightViewport), 6, 18).g > 0.95f,
        "resizing one viewport rebuilds its view and fullscreen output range");
    server.ViewportSetCamera(lightViewport, camera);
    server.CameraFree(otherCamera);
    server.ViewportSetResolution(lightViewport, IntVec2(64, 64));
    for (int frame = 0; frame < 2; ++frame)
    {
        pixel = draw();
        Color other = ReadPixel(server, server.ViewportGetTexture(lightViewport));
        Check(pixel.r > 0.95f && std::abs(pixel.g - 0.25f) < 0.02f && std::abs(pixel.b - 0.25f) < 0.02f
            && other.r < 0.02f && other.g > 0.95f && other.b < 0.02f,
            "each viewport receives its own directional, point and spot light constants");
    }
    for (size_t index = 0; index < 3; ++index)
    {
        server.Instance3DSetVisible(lightInstances[index], false);
    }
    pixel = draw();
    Check(pixel.r < 0.02f && pixel.g < 0.02f && pixel.b < 0.02f,
        "removing all visible lights clears the previous viewport light constants");
    for (size_t index = 0; index < lights.size(); ++index)
    {
        server.Instance3DFree(lightInstances[index]);
        server.LightFree(lights[index]);
    }
    server.Instance3DFree(lightMesh);
    server.ViewportFree(lightViewport);
    server.ScenarioFree(lightScenario);
    red->SetShaderResource(originalShader);

    auto samplerImage = CreateRef<Image>();
    Check(samplerImage->LoadFromRGBA8(IntVec2(2, 1), {0, 0, 0, 255, 255, 255, 255, 255}), "sampler fixture image");
    auto samplerTexture = CreateRef<TextureResource>();
    samplerTexture->m_image = samplerImage;
    Check(samplerTexture->InitGPUResources(), "sampler fixture upload");
    std::string samplerSource = BuiltinShaders::BuildSurfaceShaderSource(
        "void vertex(inout VertexContext v) {}\n"
        "void fragment(inout FragmentContext f) { f.color = float4("
        "DiffuseTexture.Sample(PointClampSampler,float2(1.375,0.5)).r,"
        "DiffuseTexture.Sample(BilinearClampSampler,float2(0.375,0.5)).r,"
        "DiffuseTexture.Sample(PointWrapSampler,float2(1.375,0.5)).r,"
        "DiffuseTexture.Sample(BilinearWrapSampler,float2(1.375,0.5)).r); }\n",
        "FixedSamplers.hlsl");
    std::string litOutput = "output.color = float4(f.color.rgb * lighting.diffuse + lighting.specular, f.color.a);";
    samplerSource.replace(samplerSource.find(litOutput), litOutput.size(), "output.color = f.color;");
    ShaderConfig samplerConfig;
    samplerConfig.m_depthMode = DepthMode::DISABLED;
    samplerConfig.m_rasterizerMode = RasterizerMode::SOLID_CULL_NONE;
    auto samplerShader = server.GetBuiltinShaderResource("FixedSamplerFixture", samplerSource, samplerConfig);
    Check(samplerShader.IsValid(), "surface source with four fixed samplers compiles");
    for (SamplerMode mode : {SamplerMode::POINT_CLAMP, SamplerMode::BILINEAR_WRAP})
    {
        red->SetShaderResource(samplerShader);
        red->SetSamplerMode(mode);
        Check(red->SetShaderParameter("diffuse_texture", Variant::FromRef(samplerTexture.Get())), "set sampler fixture texture");
        pixel = draw();
        Check(pixel.r > 0.98f && std::abs(pixel.g - 0.25f) < 0.02f && pixel.b < 0.02f
            && std::abs(pixel.a - 0.25f) < 0.02f, "fixed samplers retain filtering and repeat across material switches");
        select(red, "blend_opaque,depth_disabled,cull_disabled", Color::Red);
        Check(red->SetShaderParameter("diffuse_texture", Variant::FromRef(nullptr)), "restore ordinary material white fallback");
        Check(draw().r > 0.95f, "ordinary material draw recovers between fixed sampler draws");
    }
    auto textureShader = Ref<ShaderResource>(ResourceLoader::Load("res://Textures.mshader"));
    Check(textureShader.IsValid(), "Texture2D fixture compiles through the resource loader");
    auto redImage = CreateRef<Image>();
    Check(redImage->LoadFromRGBA8(IntVec2(1, 1), {255, 0, 0, 255}), "texture uniform red image");
    auto redTexture = CreateRef<TextureResource>();
    redTexture->m_image = redImage;
    Check(redTexture->InitGPUResources(), "texture uniform red upload");
    auto greenImage = CreateRef<Image>();
    Check(greenImage->LoadFromRGBA8(IntVec2(1, 1), {0, 255, 0, 255}), "texture uniform green image");
    auto greenTexture = CreateRef<TextureResource>();
    greenTexture->m_image = greenImage;
    Check(greenTexture->InitGPUResources(), "texture uniform green upload");
    red->SetShaderResource(textureShader);
    green->SetShaderResource(textureShader);
    Check(red->SetShaderParameter("albedo", Variant::FromRef(redTexture.Get()))
        && green->SetShaderParameter("albedo", Variant::FromRef(greenTexture.Get())), "shared shader accepts independent texture overrides");
    pixel = draw();
    Check(pixel.r > 0.15f && pixel.g < 0.01f && pixel.b < 0.01f, "first material samples its named texture and white detail fallback");
    server.Instance3DSetVisible(first, false);
    server.Instance3DSetVisible(second, true);
    pixel = draw();
    Check(pixel.g > 0.15f && pixel.r < 0.01f && pixel.b < 0.01f, "second material with shared shader samples its own texture");
    Check(green->SetShaderParameter("detail", Variant::FromRef(redTexture.Get())), "set second texture uniform");
    pixel = draw();
    Check(pixel.r < 0.01f && pixel.g < 0.01f && pixel.b < 0.01f, "two texture uniforms bind independently in a single draw");
    Check(green->ClearShaderParameterOverride("detail")
        && green->SetShaderParameter("albedo", Variant::FromRef(redTexture.Get()))
        && green->SetShaderParameter("strength", 0.5f), "update texture and mixed numeric uniform");
    redTexture = nullptr;
    pixel = draw();
    Check(pixel.r > 0.08f && pixel.r < 0.12f && pixel.g < 0.01f, "material retains texture ownership and uploads numeric offset independently");
    Check(green->SetShaderParameter("albedo", Variant::FromRef(nullptr)), "explicitly clear texture uniform");
    pixel = draw();
    Check(pixel.r > 0.08f && pixel.g > 0.08f && pixel.b > 0.08f, "cleared texture restores white without previous draw bindings");
    server.Instance3DSetVisible(first, true);
    server.Instance3DSetVisible(second, false);
    pixel = draw();
    Check(pixel.r > 0.15f && pixel.g < 0.01f, "returning to first material restores its independent texture");
    auto textureOnly = Ref<ShaderResource>(ResourceLoader::Load("res://TextureOnly.mshader"));
    Check(textureOnly.IsValid(), "texture-only shader compiles without a constant buffer");
    red->SetShaderResource(textureOnly);
    pixel = draw();
    Check(pixel.r > 0.15f && pixel.g < 0.01f, "texture-only shader samples preserved material override");
    select(red, "blend_opaque,depth_disabled,cull_disabled", Color::Red);
    std::printf("TEXTURE_UNIFORMS: PASS loader, GPU sampling, independent materials, updates, clearing and ownership\n");

    auto standard = CreateRef<StandardMaterial3D>();
    RID standardRID = server.PrepareMaterial(*standard);
    RID generated = server.GetMaterialData(standardRID)->m_shader;
    Check(server.GetShaderData(generated) != nullptr
        && generated != server.GetBuiltinShaderResource("DefaultLit", BuiltinShaders::DefaultLit)->GetShaderRID(), "standard 3D owns a generated shader");
    standard->SetTint(Color::Green);
    standard->SetDiffuseTexture(samplerTexture);
    standard->SetSamplerMode(SamplerMode::BILINEAR_WRAP);
    Check(server.PrepareMaterial(*standard) == standardRID
        && server.GetMaterialData(standardRID)->m_shader == generated, "parameter and sampling updates reuse generated shader");
    auto otherStandard = CreateRef<StandardMaterial3D>();
    Check(server.GetMaterialData(server.PrepareMaterial(*otherStandard))->m_shader != generated,
        "standard 3D instances own independent generated results");
    RID outputRID = server.ViewportGetTexture(viewport);
    server.ViewportSetResolution(viewport, IntVec2(80, 80));
    Check(server.ViewportGetTexture(viewport) == outputRID
        && server.GetTextureData(outputRID)->GetDimensions() == IntVec2(80, 80), "viewport resize keeps texture RID and refreshes dimensions");
    Check(draw().r > 0.95f, "resized viewport renders through the split pipeline");
    server.Instance3DFree(first);
    server.Instance3DFree(second);
    server.ViewportFree(viewport);
    server.CameraFree(camera);
    server.ScenarioFree(scenario);
    Check(server.GetTextureData(outputRID) == nullptr, "viewport destruction releases its output texture");
    std::printf("PIPELINE_POSTPROCESS: PASS GPU blend, depth, cull, wireframe, postprocess bypass, viewport composition and resize\n");
}

void RenderServerVerification::VerifyShutdown(App& app)
{
    app.GetEngine()->m_debugGizmos->Shutdown();
    app.GetEngine()->m_debugGizmos->Shutdown();
    auto* server = app.GetEngine()->m_renderServer;
    RID defaultShader = server->GetDefaultUnlitShaderResource()->GetShaderRID();
    RID defaultMaterial = server->PrepareMaterial(*server->GetDefaultMaterialResource());
    app.Shutdown();
    server->Shutdown();
    Check(server->GetShaderData(defaultShader) == nullptr && server->GetMaterialData(defaultMaterial) == nullptr,
        "shutdown releases builtin shader and material registrations");
    Check(!server->GetDefaultUnlitShaderResource().IsValid() && !server->GetDefaultMaterialResource().IsValid(),
        "shutdown clears storage default resource references");
    std::printf("RENDER_STORAGE: PASS pipeline independence, builtin cache and idempotent shutdown\n");
}

void PreviewDebugGizmos(App& app)
{
    auto* sceneTree = app.GetEngine()->m_sceneSystem->GetSceneTree();
    auto* viewport = static_cast<Viewport*>(sceneTree->GetRoot());
    auto* camera = MemNew<Camera3D>();
    camera->SetOrthogonal(8.f, 0.f, 10.f);
    IntVec2 dimensions = app.GetEngine()->m_windowSystem->GetClientDimensions();
    camera->SetLocalTransform(Matrix4x4(
        Vector3(0, 0, 1), Vector3(-1, 0, 0), Vector3(0, 1, 0),
        Vector3(4.f * dimensions.x / dimensions.y, 4.f, -1.f)));
    sceneTree->GetScene()->AddNode(camera);
    auto& debug = *app.GetEngine()->m_debugGizmos;
    RID const scenario = viewport->GetScenarioRID();
    debug.AddWorldSphere(scenario, Vector3(-4.f, 1.f, 1.f), 0.6f, -1.f, Color::Orange, Color::Orange);
    debug.AddWorldWireSphere(scenario, Vector3(-2.f, 1.f, 1.f), 0.6f, -1.f, Color::Green, Color::Green);
    debug.AddWorldWireCylinder(scenario, Vector3(0.f, 1.f, 0.3f), Vector3(0.f, 1.f, 1.7f),
        0.5f, -1.f, Color::Cyan, Color::Cyan);
    debug.AddWorldWireCapsule(scenario, Vector3(2.f, 0.6f, 1.f), Vector3(2.f, 1.4f, 1.f),
        0.35f, -1.f, Color::Orange, Color::Orange);
    debug.AddWorldArrow(scenario, Vector3(3.5f, 0.5f, 1.f), Vector3(4.5f, 1.5f, 1.f),
        0.12f, -1.f, Color::Green, Color::Green);
    Matrix4x4 const transform(Vector3(0.f, 0.f, 1.f), Vector3(1.f, 0.f, 0.f),
        Vector3(0.f, 1.f, 0.f), Vector3(0.f, -1.f, 1.f));
    debug.AddWorldText(scenario, "World text / Mesh + Shader + Instance RID", transform, 0.35f,
        Vector2(0.5f, 0.5f), -1.f, Color::White, Color::White);
    debug.AddScreenText(viewport->GetViewportRID(), "DebugGizmos: ordinary Scenario + Canvas rendering",
        AABB2(Vector2(24.f, 72.f), Vector2(1200.f, 112.f)), 28.f, Vector2::Zero, -1.f);
    debug.AddMessage(viewport->GetViewportRID(), "Persistent message", -1.f, Color::White, Color::White);
    debug.AddMessage(viewport->GetViewportRID(), "Newer message / expires after 5 seconds", 5.f,
        Color::Green, Color::Orange);
    glfwSetWindowTitle(app.GetEngine()->m_windowSystem->GetGLFWWindow(), "DebugGizmos Preview");
    while (!app.IsQuitting())
    {
        app.RunFrame();
    }
}

int main(int argc, char** argv)
{
	try
	{
		MingRunConfig config;
		config.mode = MingRunMode::Game;
		config.projectPath = argc > 1 ? std::filesystem::absolute(argv[1]) : std::filesystem::absolute(argv[0]).parent_path().parent_path() / "Temporary" / "ShaderLifecycleVerification" / "Project";
		App app(config);
		app.Startup();
		Check(!app.IsQuitting(), "preview startup");
		if (argc > 2 && std::string(argv[2]) == "--shadow-preview")
		{
			RenderServerVerification::VerifyShadowReceiving(app, true);
			return 0;
		}
		bool const debugPreview = argc > 2 && std::string(argv[2]) == "--debug-gizmos-preview";
		bool preview = debugPreview || argc == 1 || (argc > 2 && std::string(argv[2]) == "--preview");
		for (int index = 2; index < argc; ++index)
		{
			if (std::string(argv[index]) == "--preview")
			{
				preview = true;
			}
		}
		glfwSetWindowTitle(app.GetEngine()->m_windowSystem->GetGLFWWindow(), "MShader Preview");
		if (!preview)
		{
			glfwHideWindow(app.GetEngine()->m_windowSystem->GetGLFWWindow());
		}
		if (argc > 2 && std::string(argv[2]) == "--render-graph-only")
		{
			RenderServerVerification::VerifyRenderGraph(app);
			RenderServerVerification::VerifyMainLightShadow(app);
			RenderServerVerification::VerifyShadowReceiving(app);
			std::printf("RENDER_GRAPH: PASS graph execution and main light shadow depth\n");
			return 0;
		}
		if (argc > 2 && std::string(argv[2]) == "--canvas-only")
		{
			RenderServerVerification::VerifyDebugGizmos(app);
			VerifyCanvasTextureRIDs(app);
			RenderServerVerification::VerifyCanvasGeometry(app);
			Populate(app);
			for (int frame = 0; frame < 4; ++frame)
			{
				app.RunFrame();
			}
			VerifyImage(app, config.projectPath.parent_path());
			std::printf("CANVAS: PASS indexed text, cached geometry, independent Diffuse bindings and 3D textures\n");
			std::fflush(stdout);
			if (preview)
			{
				while (!app.IsQuitting())
				{
					UpdatePreviewLayout(app);
					app.RunFrame();
				}
			}
			updatingMaterial = nullptr;
			parameterMaterials.clear();
			app.Shutdown();
			return 0;
		}
		Check(!ResourceLoader::Load("res://Bad.mshader").IsValid(), "HLSL compilation failure returns no resource");
		VerifyParsing();
		RenderServerVerification::VerifyRenderData(app);
		RenderServerVerification::VerifyRenderGraph(app);
		RenderServerVerification::VerifyMainLightShadow(app);
			RenderServerVerification::VerifyShadowReceiving(app);
		RenderServerVerification::VerifyPipelineAndPostProcess(app);
		RenderServerVerification::VerifyDebugGizmos(app);
		if (debugPreview)
		{
			PreviewDebugGizmos(app);
			return 0;
		}
		VerifyCanvasTextureRIDs(app);
		RenderServerVerification::VerifyCanvasGeometry(app);
		Populate(app);
		for (int frame = 0; frame < 4; ++frame)
		{
			app.RunFrame();
		}
		VerifyImage(app, config.projectPath.parent_path());
		updatingMaterial->m_target = parameterMaterials[0];
		app.RunFrame();
		Check(parameterMaterials[0]->GetShaderParameter("rgb").As<Vector3>() == Vector3(0.f, 0.f, 1.f),
			"later request collection updates the earlier material");
		VerifyImage(app, config.projectPath.parent_path(), true);
		for (int frame = 0; frame < 3; ++frame)
		{
			app.RunFrame();
		}
		VerifyImage(app, config.projectPath.parent_path(), true);
		std::printf("SHADER_ENGINE: PASS resource loading, mesh rendering and image readback\n");
		std::fflush(stdout);
		if (preview)
		{
			while (!app.IsQuitting())
			{
				UpdatePreviewLayout(app);
				app.RunFrame();
			}
		}
		updatingMaterial = nullptr;
		parameterMaterials.clear();
		RenderServerVerification::VerifyShutdown(app);
		return 0;
	}
	catch (std::exception const& error)
	{
		std::fprintf(stderr, "SHADER_ENGINE: FAIL %s\n", error.what());
		return 1;
	}
}
