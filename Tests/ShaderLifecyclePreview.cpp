#include "MingEngine/Scene/Resource/StandardMaterial2D.hpp"
#include "MingEngine/Scene/Resource/StandardMaterial3D.hpp"
#include "MingEngine/Core/Object/ClassDatabase.hpp"
#define NOMINMAX
#include "MingEngine/Engine/Application/App.hpp"
#include "MingEngine/Engine/Application/Engine.hpp"
#include "MingEngine/Engine/Render/SpriteSheet.hpp"
#include "MingEngine/Engine/Render/RenderServer.hpp"
#include "MingEngine/Engine/Render/BuiltinShaders.hpp"
#include "MingEngine/Engine/Render/DebugGizmos.hpp"
#include "MingEngine/Core/IO/ResourceLoader.hpp"
#include "MingEngine/Scene/Core/SceneTree.hpp"
#include "MingEngine/Scene/Core/Viewport.hpp"
#include "MingEngine/Scene/3D/Camera3D.hpp"
#include "MingEngine/Scene/3D/Light3D.hpp"
#include "MingEngine/Scene/3D/MeshInstance3D.hpp"
#include "MingEngine/Scene/GUI/Label.hpp"
#include "MingEngine/Scene/GUI/TextureRect.hpp"
#include "MingEngine/Core/IO/Image.hpp"
#include "MingEngine/Scene/Resource/ShaderMaterial.hpp"
#include "MingEngine/Scene/Resource/SurfaceTool.hpp"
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
	camera->SetLocalPosition(Vector3(0.f, 0.f, -1.f));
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

void VerifyRenderData(App& app)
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

void VerifyPipelineAndPostProcess(App& app)
{
    auto& server = *app.GetEngine()->m_renderServer;
    RID viewport = server.ViewportCreate();
    RID camera = server.CameraCreate();
    RID scenario = server.ScenarioCreate();
    server.ViewportSetResolution(viewport, IntVec2(64, 64));
    server.ViewportSetActive(viewport, true);
    server.CameraSetOrthographic(camera, 2.f, 0.f, 1.f);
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
    RID custom = server.TextureCreateRenderTarget("CustomFixture", IntVec2(64, 64));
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

    DebugGizmos::AddWorldAABB(AABB3(Vector3(0.25f, 0.25f, 0.1f), Vector3(1.75f, 1.75f, 0.2f)),
        -1.f, Color::Green, Color::Green, DebugRenderMode::ALWAYS);
    Check(draw().g > 0.95f, "world gizmos use the shared server upload and 3D draw path");
    DebugGizmos::Clear();
    Check(draw().r > 0.95f, "clearing world gizmos releases their geometry and restores scene color");

    server.Instance3DSetRenderPass(first, RenderRequestPass::Skybox);
    Check(draw().r > 0.95f, "skybox pass renders into scene color");
    select(green, "depth_disabled,cull_disabled", Color::Green);
    server.Instance3DSetVisible(second, true);
    Check(draw().g > 0.95f, "opaque pass executes after skybox pass");
    server.Instance3DSetRenderPass(first, RenderRequestPass::EditorOverlay);
    Check(draw().r > 0.95f, "editor overlay executes after copying opaque scene color");
    server.Instance3DSetRenderPass(first, RenderRequestPass::Opaque);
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
        && generated != server.GetDefaultLitShaderResource()->GetShaderRID(), "standard 3D owns a generated shader");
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
		bool preview = argc == 1 || (argc > 2 && std::string(argv[2]) == "--preview");
		glfwSetWindowTitle(app.GetEngine()->m_windowSystem->GetGLFWWindow(), "MShader Preview");
		if (!preview)
		{
			glfwHideWindow(app.GetEngine()->m_windowSystem->GetGLFWWindow());
		}
		Check(!ResourceLoader::Load("res://Bad.mshader").IsValid(), "HLSL compilation failure returns no resource");
		VerifyParsing();
		VerifyRenderData(app);
		VerifyPipelineAndPostProcess(app);
		VerifyCanvasTextureRIDs(app);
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
		app.Shutdown();
		return 0;
	}
	catch (std::exception const& error)
	{
		std::fprintf(stderr, "SHADER_ENGINE: FAIL %s\n", error.what());
		return 1;
	}
}
