# Ming Shader 生命周期

## 字体图集 / Font atlas

TextServer 按字体和字号缓存 RGBA8 图集，普通页为 1024 x 1024，字形四周保留 1 像素透明白色间隔。按行分配，满页后新增页，超大字形使用足够大的页；旧字形位置和纹理 RID 保持不变。首次出现新字形时复用 TextureRefresh 整张重建上传，重复字形不上传，因此首次集中加载新字符的开销仍然较高。

`GlyphTexture::m_sourceRect` 是图集中的像素区域。Label、Button、LineEdit、OutputPanel 和 DebugObject 使用该区域。UI 文字控件按连续图集纹理生成索引几何；RenderServer 不再自动合批。DebugObject 保留原有文字提交路径。

TextServer caches RGBA8 atlas pages per font and size. Regular pages are 1024 x 1024 with one transparent-white padding pixel around each glyph. New glyphs refresh the whole page through the existing TextureRefresh path; cached glyphs do not upload. Page dimensions, texture RIDs and existing glyph regions stay stable. Full pages allocate another page; oversized glyphs receive a sufficiently large page.

现有 Canvas-only 验证覆盖：不同字形共享图集时的实际 Draw 次数、刷新后的 GPU alpha、旧字形 CPU 像素保留、缓存命中、空格、不同字号、换页、超大字形及字体纹理释放；同时运行现有 DebugGizmos 屏幕和世界文字验证。

The existing Canvas-only command below checks actual Draw counts for distinct glyphs sharing a page, GPU alpha after refresh, earlier CPU pixel preservation, cache hits, spaces, separate sizes, page rollover, oversized glyphs and font texture lifetime. It also runs the existing DebugGizmos checks for screen/world text and target cleanup.

桌面检查：临时 ShaderParameterPreview 编辑器中，100% 和 125% 缩放的文字、按钮、标签显示正常；125% 下完成 Create Node 搜索输入、清除和列表滚动裁剪。已恢复原先的 125% 设置。OutputPanel 本次只查看空内容状态，非空日志的桌面显示未验证。Godot 参考为本地 modules/text_server_fb/text_server_fb.cpp 的按字体和字号管理纹理页；Ming 保留现有光栅化和 Canvas 绘制约定。

Desktop review: editor text, buttons and labels inspected at 100% and 125%; Create Node input, clearing and list scrolling/clipping exercised at 125%. Original 125% setting restored. OutputPanel was inspected only with empty content; populated-log desktop rendering remains unverified. Godot reference: local modules/text_server_fb/text_server_fb.cpp per-font/size texture pages; Ming retains its existing rasterization and Canvas drawing conventions.

## Canvas 几何缓存与文字提交 / Canvas geometry caching and text submission

RenderServer 不再自动合并矩形，也不再持有 Viewport 批次 buffer 池。Label、Button、LineEdit 和 OutputPanel 按字形顺序累计位置、颜色和归一化 UV，每个可见字形 4 个顶点、6 个索引；切换图集纹理或结束文字段时提交一条 CommandTriangles。不同控件不合并，不改变背景、图标、选区和光标的覆盖顺序。

RenderServer no longer batches rectangles or owns a per-viewport batch-buffer pool. Label, Button, LineEdit and OutputPanel submit indexed geometry per consecutive atlas-texture run: four vertices and six indices per visible glyph. Draw order remains unchanged, including backgrounds, icons, selection and caret commands.

每条 command 拥有自己的 GPU buffers。新增 command 初始为 dirty，有效位置、裁剪范围或矩形纹理尺寸变化时更新几何；静态后续帧复用已上传内容。索引未变化时不重复上传 IB；完全裁空结果也可复用。索引文字 command 保留 TextureResource 引用，普通纹理矩形继续只保存 RID。字体图集原位更新像素不使已有文字几何失效。

Each command owns its GPU buffers and starts dirty. Effective position, clip changes and rectangle texture-dimension changes invalidate geometry; unchanged frames reuse GPU contents. Unchanged indices are not uploaded again. Indexed text commands retain their TextureResource; ordinary texture rectangles retain only RIDs. In-place atlas pixel refresh preserves existing text geometry.

QueueRedraw 只登记待重绘请求；Engine 在渲染前完成布局并通过 SceneTree 统一清空和重建请求节点的命令。同一节点的重复请求合并，绘制回调内的新请求留到下一次 flush；销毁和退出树的请求安全跳过，重新入树会请求重画。

QueueRedraw records pending work. Before rendering, Engine finishes layout and SceneTree rebuilds each requested CanvasItem once using its latest state. Requests raised while drawing survive until the next flush; detached or destroyed nodes are skipped, and reentry requests fresh drawing.

`RenderRequest::m_canvas` 携带独立的 Diffuse 图片与 sampler，替代通用 `m_textureOverrides`。`BindMaterial()` 只绑定材质；Canvas 绘制随后绑定 t0/s0。未提供 Canvas 数据的普通 3D 请求保持材质纹理绑定；Canvas 空图片使用白纹理。材质为空仍使用默认 StandardMaterial2D / StandardMaterial3D。

Canvas Diffuse inputs remain independent of material parameters; ordinary 3D draws retain their material textures. Texture RID ownership, refresh and SubViewport resolution follow the existing rules below.

```powershell
.\Tests\RunShaderLifecycleVerification.ps1 -SkipBuild -CanvasOnly -PreviewExecutable CanvasGeometryVerification.exe
# Add -Preview to keep the existing shader/Canvas gallery visible after verification.
```

局部验证检查实际 Draw 次数、索引字形 GPU alpha、静态零几何上传、移动时复用 IB、父级移动与裁剪、无效索引、图集刷新/分页/生命周期、普通矩形、SubViewport 和 3D 材质回归，以及重绘合并、绘制内再次请求、退出/重新入树和销毁。GetDrawCallCount 与 GetGeometryUploadCount 均为 Backend 生命周期累计值，局部检查使用前后差值；几何上传计数不包含常量缓冲区。

The focused checks cover actual Draw counts, indexed glyph GPU alpha, zero static geometry uploads, index reuse on movement, parent movement and clipping, invalid indices, atlas refresh/pages/lifetime, ordinary rectangles, SubViewport and 3D materials. Redraw checks cover coalescing, requests raised while drawing, exit/reentry and destruction. Geometry-upload counts exclude constant buffers.

本轮 Debug / Release 构建、Canvas GPU 像素与绘制/上传计数验证通过；嵌套 Inspector 验证通过 216 项检查。已查看本轮导出的 100% / 125% 画面，桌面 ShaderTest 菜单开关、Create Node 输入/全选/短文本替换/光标/清除/滚动裁剪、取消和材质预览通过。非空 Output 日志的桌面检查未覆盖。隐藏窗口验证先消费原生失焦事件，再注入模拟焦点，避免菜单被下一帧失焦事件关闭。

Debug/Release builds and Canvas GPU pixel, Draw-count and upload-count checks passed; nested Inspector passed 216 checks. Current 100%/125% exported images were inspected. Desktop ShaderTest checks passed menu opening/dismissal, Create Node typing/select-all/shorter replacement/caret/clearing/scroll clipping/cancellation and material preview. Populated Output logs were not checked on desktop. The hidden-window fixture drains native focus-loss events before injecting synthetic focus so that the next frame does not close its menu.

## 固定表面采样器 / Fixed surface samplers

表面 shader 提供 `PointClampSampler`、`BilinearClampSampler`、`PointWrapSampler`、`BilinearWrapSampler`，分别保留 `s12`、`s13`、`s14`、`s15`。纹理槽位与 sampler 槽位独立。Bilinear 沿用现有过滤状态，包含线性 mip 过滤。`DiffuseSampler` 继续遵循材质或 CanvasItem 最终生效的采样设置，修改设置不重新编译 shader。

Surface shaders reserve sampler slots s12–s15 for the four fixed samplers listed above. Texture slots are independent. Bilinear retains the existing filter state, including linear mip filtering. DiffuseSampler follows the effective material or CanvasItem sampling settings without recompilation.

```hlsl
shader_type spatial;

void fragment(inout FragmentContext f)
{
    f.color = DiffuseTexture.Sample(BilinearWrapSampler, f.uv * 4.0);
}
```

## 生成式标准材质 / Generated standard material

StandardMaterial3D 首次准备时生成现有等价表面源码，通过 RenderServer 请求编译，并持有自己的 ShaderResource。后续准备复用结果；tint、纹理和 sampler 更新不触发编译。不增加功能变体或新的法线／SGE 计算。首次编译失败按实例报告一次并使用现有绘制回退。StandardMaterial2D 保持原有流程。

Each StandardMaterial3D generates equivalent surface source on first preparation, requests compilation through RenderServer, and owns its ShaderResource. Later preparation reuses it; tint, texture and sampler updates do not recompile. No feature variants or new normal/SGE calculations are added. Initial compilation failure is reported once per instance and uses the existing rendering fallback. StandardMaterial2D keeps its current flow.

## Canvas 纹理生命周期 / Canvas texture ownership

普通纹理矩形接口与 CommandRect 只保存纹理 RID，由节点或资源保留纹理，矩形命令不会保活临时纹理。新增索引几何接口由 CommandTriangles 保留 TextureResource 引用，清空命令后释放。绘制时从 RID 查询最新 GPU 数据；原位刷新继续生效，已释放或过期 RID 安全跳过。Viewport 矩形仍保存 viewport RID，并在绘制时解析输出纹理。

Texture rectangle commands store only RIDs; nodes or resources must retain those textures. Indexed geometry commands retain their TextureResource until commands are cleared. Rendering resolves current GPU data by RID; in-place refreshes remain visible and stale RIDs are skipped. Viewport rectangles retain a viewport RID and resolve its output texture during rendering.

资源加载使用 `.mshader`，首个声明必须为 `shader_type spatial;`。两个普通 HLSL 回调均可省略，引擎会补空函数。引擎自动提供 Context、常量和 GPU 入口，不需要用户调用默认初始化函数。

```hlsl
shader_type spatial;

void vertex(inout VertexContext v)
{
    v.modelPosition.y += 1.0;
}

void fragment(inout FragmentContext f)
{
    f.color.rgb = float3(1.0, 0.0, 0.0);
}
```

原始位置 `(2, 3, 4)` 在 `vertex()` 中成为 `(2, 4, 4)`，引擎随后计算世界、相机、渲染和裁剪坐标。这里的 Y 是模型空间 Y，会受到模型旋转和缩放影响。变形不会自动重算法线或切线。

## 字段和执行时机

| Context | 字段 | 权限 | 默认值和写入效果 |
|---|---|---|---|
| Vertex | `float3 modelPosition` | 读写 | Mesh 模型空间位置，写入后参与坐标变换 |
| Vertex | `float3 modelNormal` | 读写 | Mesh 模型空间法线，写入后参与方向变换 |
| Vertex | `float3 modelTangent` | 读写 | Mesh 模型空间切线，写入后参与方向变换 |
| Vertex | `float3 modelBitangent` | 读写 | Mesh 模型空间副切线，写入后参与方向变换 |
| Vertex | `float2 uv` | 读写 | Mesh UV，插值后用于默认采样 |
| Vertex | `float4 color` | 读写 | Mesh RGBA，插值后参与默认表面颜色 |
| Fragment | `float3 worldPosition` | 只读约定 | 变形后的插值世界位置 |
| Fragment | `float3 worldNormal` | 读写 | 插值世界法线，写入后用于光照与场景法线输出 |
| Fragment | `float2 uv` | 只读约定 | 插值 UV，默认采样已完成 |
| Fragment | `float4 vertexColor` | 只读约定 | 插值顶点 RGBA |
| Fragment | `float4 color` | 读写 | Diffuse 采样 × 顶点颜色 × ModelColor；光照前的表面 RGBA |

执行顺序：初始化顶点 → `vertex(v)` → 坐标及方向变换 → 光栅化与插值 → 默认 Diffuse 采样和颜色组合 → `fragment(f)` → 光照 → Alpha 裁剪 → 颜色及场景法线输出。

`fragment()` 后不会再自动乘一次纹理、顶点颜色或 Tint。写入红色仍会受到光照影响；A 小于 `0.01` 时裁剪，等于 `0.01` 时保留，也可以主动调用 HLSL `clip()`。

只读是接口约定，不是 HLSL 成员级编译限制。修改 `f.uv`、`f.vertexColor` 不会重做默认采样或颜色组合；后续引擎光照使用保存的原始世界位置，不消费修改后的 `f.worldPosition`。可在回调中自行采样 `DiffuseTexture.Sample(DiffuseSampler, ...)` 并赋给 `f.color`。

法线变换沿用当前实现。光照函数内部会归一化法线，场景法线输出沿用原始编码方式；自行写入法线时应提供单位世界法线。Normal 和 SGE 贴图的默认采样、额外表面参数不在本次接入范围。

公共只读数据包括 `ModelToWorldTransform`、`ModelColor`、相机矩阵、`ScreenSize`、`CameraNear`、`CameraFar`、`Time`、`DeltaSeconds` 和现有灯光数据。`Time`/`DeltaSeconds` 来自当前系统时钟。纹理和常量继续由现有绘制路径绑定。

## 迁移完整 Shader

通过资源加载器加载的 `.mshader` 统一是 3D Lit 函数式 Shader，不接受完整阶段入口。把模型空间顶点修改放进 `vertex()`，把光照前表面处理放进 `fragment()`。重复的 Context、常量、入口声明会导致编译冲突。预处理指令原样交给 HLSL 编译器；MShader 声明和回调不能依赖预处理结果。编译错误通过 `#line` 对应用户原始行号。

引擎内部直接调用 `CreateShader()` 仍接收完整 HLSL，入口统一为 `VertexMain` 和 `FragmentMain`。原 `PixelMain`、`VertexToPixel`、`PixelOutput` 分别改名为 `FragmentMain`、`VertexToFragment`、`FragmentOutput`。D3D11 API 类型名称及 `ps_5_0` 保留。

## 验证和预览

在仓库根目录运行：

```powershell
.\Tests\RunShaderLifecycleVerification.ps1
# 已完成同一版本 Debug 构建时复用产物：
.\Tests\RunShaderLifecycleVerification.ps1 -SkipBuild
# 打开真实引擎窗口，关闭窗口退出：
.\Tests\RunShaderLifecycleVerification.ps1 -SkipBuild -Preview
```

验证包含 D3D11 WARP 编译、顶点流输出、颜色/法线附件读回，以及真实引擎通过资源加载器加载示例并绘制网格。预览从左至右显示空回调、模型 Y 上移 1 单位、光照前改红；`preview.ppm` 输出至 `Temporary/ShaderLifecycleVerification/`。测试项目和编译产物也只写入 Temporary 与 Run。

同目录 `Empty.mshader`、`MoveUp.mshader`、`Red.mshader`、`Uniforms.mshader` 是可直接复用的最小示例。


## MShader parameters

Place `uniform` declarations before ordinary HLSL definitions. Supported types are `int`, `float`, `float2`, `float3`, `float4`, `Texture2D`. Integers remain signed 32-bit HLSL integers. Numeric defaults accept signed numeric literals and vector constructors with matching numeric components; omitted numeric defaults are zero.

### Texture2D uniforms / 纹理参数

`uniform Texture2D albedo;` exposes a `TextureResource` field in the material Inspector. Assign it with `SetShaderParameter("albedo", texture)` or the existing resource picker/drop control. Each material keeps its own texture values even when sharing a shader. An unassigned or explicitly cleared texture samples the existing white fallback. Texture uniforms have no initializer, array or hint syntax in this version.

`uniform Texture2D albedo;` 会在材质 Inspector 中显示纹理资源字段，可使用资源选择器、拖放或 `SetShaderParameter("albedo", texture)` 赋值。共用 shader 的材质分别保存纹理参数；未赋值或清空时沿用白色纹理回退。本版纹理声明不支持初始值、数组或 hint。

```hlsl
shader_type spatial;
uniform Texture2D albedo;

void fragment(inout FragmentContext f)
{
    f.color = albedo.Sample(BilinearWrapSampler, f.uv);
}
```

Custom textures use `t3` through `t15` in declaration order; `t0` through `t2` remain reserved for built-in surface textures. Texture and numeric declarations may be interleaved without consuming each other's slots. The shader preview includes a checkerboard Texture2D example using `Textures.mshader`; `TextureOnly.mshader` covers texture-only declarations.

自定义纹理按声明顺序使用 `t3–t15`，内置表面纹理保留 `t0–t2`。纹理与数值 uniform 可以混排，分别分配纹理槽位与常量偏移。shader 预览包含使用 `Textures.mshader` 的棋盘格纹理示例；`TextureOnly.mshader` 覆盖纯纹理声明。

Shader parameter groups appear before the shader and sampling fields in both standalone and nested material Inspectors. Values and overrides continue to be saved on the material.

独立和内嵌材质 Inspector 均将 shader 参数分组显示在 shader 与采样属性之前；参数值及覆盖仍保存于材质。

```hlsl
shader_type spatial;
uniform float height = 0.5;
uniform float3 tint = float3(1.0, 0.0, 0.0);

void vertex(inout VertexContext v)
{
    v.modelPosition.y += height;
}

void fragment(inout FragmentContext f)
{
    f.color.rgb = tint;
}
```

```cpp
auto shader = Ref<ShaderResource>(ResourceLoader::Load("res://Uniforms.mshader"));
auto material = CreateRef<ShaderMaterial>();
material->SetShaderResource(shader);
material->SetShaderParameter("height", 1.0f);
material->SetShaderParameter("rgb", Vector3(1.0f, 0.0f, 0.0f));
meshInstance->SetMaterialOverride(material);
```

Types strictly match `int`, `float` and `Vector2/3/4`. Unknown names or mismatched types return false and preserve the previous value. RenderRequest stores a Material RID. RenderServer packs the latest numeric values into MaterialData when the draw resolves that RID. RenderServer uploads its byte vector to a reusable constant buffer at b6 before each draw and unbinds b6 for materials without constants. Updating a shared material before drawing affects all requests that use it. Materials sharing a Shader retain independent values. Shader replacement or resource reload preserves matching names and types. New parameters and type changes use the new declaration defaults; removed parameters are discarded.

The parser checks top-level declarations, callback signatures and delimiter boundaries without an AST. Ordinary HLSL and preprocessor directives pass through. MShader declarations and callbacks must appear directly in the main file, independently of macros, conditional compilation and include files. No canvas_item, texture uniform declarations, arrays or matrices are provided. Shader parameters support Inspector editing and material resource persistence.

Run `Tests/RunShaderLifecycleVerification.ps1 -SkipBuild` after a Debug build. It checks parser failures, defaults, type validation, resource reload and GPU readback of six meshes, including runtime updates and shared-Shader materials. Add `-Preview` for a visible preview. `Bad.mshader` intentionally exercises compiler failure diagnostics.

After running the verification script, double-click `Run/ShaderLifecyclePreview.exe` to reopen the generated preview project. Close its window to exit. The executable is a local build artifact.

## ???? / Material resources

`MaterialResource` ????? Shader?????????????????????????????`StandardMaterial2D` ?? Tint?Blend?Filter?Repeat??????????`StandardMaterial3D` ????????????????`ShaderMaterial` ?? Shader??????????????Standard ????????? Shader?

CanvasItem ??????????????????? 2D ????????????????? CanvasItem Filter/Repeat ?????????? StandardMaterial2D???? SetMaterial ???? MaterialResource ?????????????????????????

Shader ????????????????????????????????????????????????????????? GPU ????????????????????????????

The base owns common storage and exposes no material configuration API. StandardMaterial2D exposes Tint, Blend, Filter and Repeat; draw commands supply textures. StandardMaterial3D exposes fixed surface parameters and draw states. ShaderMaterial exposes shader selection, named parameters and draw states. CanvasItem uses its assigned material or the engine default 2D material, without parent material inheritance. External legacy resources require migration to concrete material types.

The visible shader preview also contains 2D default/nearest/tinted samples and a StandardMaterial3D sample. Run the editor resource checks with `Tests/RunEditorProjectVerification.ps1 -SkipBuild -ResourcesOnly`; run managed material checks with `Tests/RunApplicationLifecycleVerification.ps1 -SkipBuild -Modules --verify-managed`.

## Shader 参数 Inspector / Shader parameter Inspector

选中 ShaderMaterial 后，自定义 uniform 按声明顺序及分组显示。普通 float2/3/4 使用分量数值框；hint_color、hint_range 和 hint_enum 分别提供颜色、范围和枚举编辑。拖动实时更新材质预览，松开提交一条撤销记录；恢复默认按钮清除显式覆盖。材质只保存覆盖值，未覆盖参数跟随 shader 默认值；等于默认值的显式覆盖仍可恢复默认。

Selecting a ShaderMaterial exposes custom uniforms in declaration and group order. Ordinary vectors use component fields; hint_color, hint_range and hint_enum select color, range and enum editors. Drags preview live and commit one undo action. Restore Default removes the explicit override. Only overrides are serialized; unmodified parameters follow shader defaults. An explicit value equal to the default remains an override.

```powershell
# 自动验证 / Automated checks
.\Tests\RunEditorProjectVerification.ps1 -SkipBuild -ResourcesOnly
# 打开已选中示例材质的编辑器 / Open the editor with the sample material selected
.\Tests\RunEditorProjectVerification.ps1 -SkipBuild -PreviewShaderParameters
```

交互预览每次在 `Temporary/ShaderParameterPreview` 重新生成独立示例。可调整范围、浮点颜色、枚举及普通数值，撤销重做、恢复默认和保存；关闭窗口退出。提示相关截图位于 `Temporary/ShaderParameterEvidence`。

The interactive preview regenerates an isolated sample in `Temporary/ShaderParameterPreview`. Edit ranges, floating-point colors, enums and ordinary numbers, undo/redo, restore defaults, or save; close the window to exit. Hint screenshots are stored in `Temporary/ShaderParameterEvidence`.

MaterialResource stores user parameters without owning a GPU constant buffer. ShaderResource and TextureResource keep stable RIDs for ShaderData and TextureData owned by RenderServer. MaterialData stores a Shader RID, texture RID binding vector and parameter byte vector. RenderRequest keeps a Material RID and optional command texture overrides; it has no owning GPU reference. Resource destruction invalidates the registration rather than retaining earlier draw snapshots.

The engine preview also checks alternating 16-byte and 64-byte material layouts, b6 unbinding in both stages, latest parameter values when a later request changes an earlier material, and distinct Canvas textures sharing one material. SmallUniforms.mshader keeps the vertex-deformation preview while exercising the smaller layout.


## Uniform hints / 参数提示

```hlsl
shader_type spatial;

group_uniforms Appearance;
uniform float opacity : hint_range(0, 1, 0.01) = 0.8;
uniform float4 tint : hint_color = float4(0.12345, 0.5, 0.8, 1);

group_uniforms Effect;
uniform int mode : hint_enum("Normal", "Glow", "Outline") = 0;
uniform int count : hint_range(0, 16) = 4;

group_uniforms;
uniform float strength = 1;

void fragment(inout FragmentContext f)
{
    f.color = tint * opacity * strength;
}
```

`hint_range(min, max[, step])` supports scalar float/int. Omitted steps are 0.001/1. Bounds must be ordered and the step positive; int ranges use integer literals. The Inspector enforces the editing range; runtime setters retain strict types without clamping values.

`hint_color` applies only to float4. Material properties, saved overrides and C++/C# APIs use Color with four 32-bit floating-point channels; ordinary float4 uses Vector4. RGB numeric fields accept negative and above-one values. HSV and Hex editing require ordinary-range RGB (Hex also requires ordinary-range alpha); previews clamp a copy without changing the value. Alpha editing uses 0-1. Hex and byte images round to 8-bit channels at conversion boundaries. Vertex and uniform uploads preserve the floating-point values. Existing UNORM render targets still clamp and quantize when written; this change does not add HDR rendering or color-space conversion.

`hint_enum("A", "B")` applies only to int, with values 0, 1, etc. Labels must be nonempty and cannot contain commas, colons or escapes. One hint is allowed per parameter. Explicit enum values and nested groups are not supported.

`group_uniforms Name;` starts or switches a single-level Inspector group. `group_uniforms;` ends it; subsequent parameters return to Shader Parameters. Grouping never changes parameter names or GPU storage. All declarations precede ordinary HLSL definitions.

Each constant has a 16-byte slot; m_byteSize records only its payload: int/float=4, float2=8, float3=12, float4=16 bytes.

颜色参数与普通颜色统一使用四浮点 Color，普通 float4 仍使用 Vector4。RGB 数值允许负数和大于 1；扩展 RGB 禁用 HSV、Hex 编辑，Alpha 编辑限制为 0～1，预览仅截断副本。Hex 和字节图片在转换边界量化；顶点及 uniform 上传保留原值，中间 UNORM 目标仍在写入时截断，不引入 HDR 流程或颜色空间转换。旧字节颜色数据及颜色 uniform 的 Vector4 数据需迁移为新格式，不自动猜测旧数值含义。单层分组不改变参数名，所有声明仍须位于 HLSL 定义之前。

范围提示仅用于 float/int，省略步长时分别使用 0.001/1；它限制面板编辑，不裁剪运行时 setter 的值。枚举提示仅用于 int，非空选项依次对应 0、1、2，不支持逗号、冒号或转义字符。一个参数只接受一个提示。颜色控件保留浮点 RGBA 精度，十六进制和屏幕取色沿用来源的 8 位精度。

Focused verification and a directly openable editor preview:

```powershell
.\Tests\RunEditorProjectVerification.ps1 -SkipBuild -ShaderHintsOnly
.\Tests\RunEditorProjectVerification.ps1 -SkipBuild -PreviewShaderParameters
```

The preview project is generated under `Temporary/ShaderParameterPreview/`; screenshots are stored in `Temporary/ShaderParameterEvidence/`. Use `-PreviewShaderParameters -BuildOnly` to prepare `Run/ShaderParameterPreview.exe`, which can then be opened directly. Shader/GPU checks use `Tests/RunShaderLifecycleVerification.ps1 -SkipBuild`.

使用 `-PreviewShaderParameters -BuildOnly` 可生成能直接双击打开的 `Run/ShaderParameterPreview.exe`。测试项目和本地设置均写入 Temporary，截图单独保存，避免作为项目资源导入。

## Render modes / 渲染模式

```glsl
shader_type spatial;
render_mode blend_alpha, depth_read_only_less_equal, cull_disabled;
```

Optional `render_mode` appears once after `shader_type` and before HLSL definitions. It may be interleaved with uniform declarations. Unknown, duplicate or conflicting modes are errors with the original file, line and column. The declaration is erased before HLSL compilation while preserving line positions.

| Dimension | Keywords | Default |
| --- | --- | --- |
| Blend | `blend_opaque`, `blend_alpha`, `blend_additive` | `blend_opaque` |
| Depth | `depth_disabled`, `depth_read_only_always`, `depth_read_only_less_equal`, `depth_read_write_less_equal` | `depth_read_write_less_equal` |
| Cull | `cull_back`, `cull_disabled` | `cull_back` |
| Fill | `solid`, `wireframe` | `solid` |

Render modes belong to ShaderData and apply whenever the backend binds that shader, including postprocessing. StandardMaterial2D uses Alpha / Read Only Always / Solid Cull None; StandardMaterial3D uses Opaque / Read Write Less Equal / Solid Cull Back. Materials no longer expose blend, depth or rasterizer overrides. Existing serialized material state properties must be removed and custom behavior moved into a shader declaration. Sampler settings and CanvasItem filter/repeat remain unchanged.

`render_mode` 可省略，最多声明一次，位于 `shader_type` 之后、HLSL 定义之前，可与 uniform 声明交错。未知、重复或冲突设置报告原文件行列；解析后擦除声明并保留行号。三个渲染状态由 ShaderData 统一提供，材质不再覆盖。旧资源中的材质状态属性需移除，特殊行为改由 Shader 声明。标准 2D 固定使用透明混合、不写深度及不剔除背面；标准 3D 固定使用不透明、深度读写及背面剔除。采样和 CanvasItem filter/repeat 接口保持原样。

Shared materials resolve the latest data at draw time: submitting red A, changing that material to blue, then submitting B makes both blue when drawn together. Use separate materials for independent values. Shader/texture reload updates the payload behind the stable RID; failed compilation keeps the previous resource usable. Runtime render targets use TextureData without an extra TextureResource.

共享材质在绘制时读取最新值：先以红色提交 A，再将同一材质改蓝并提交 B，统一绘制时两个都蓝。独立参数使用不同材质。Shader 和纹理重载保留 RID 并更新 GPU 数据；失败不替换旧资源。Viewport 和后处理临时纹理只注册 TextureData，不创建额外 TextureResource。

The shader lifecycle harness verifies GPU blending, depth tests/writes, culling, wireframe, postprocess bypass with configured passes and custom inputs/outputs, stale RIDs and viewport resize. Postprocess execution and Ping/Pong allocation are temporarily disabled; the scene color is copied unchanged before UI composition. Invalid-input fixtures intentionally emit diagnostics.

????????????? Ping/Pong ??????????????? UI???????????????????3D ? 2D ?????????? Viewport ??????

## RenderStorage / RenderGraph ??

`RenderServer` ?? `RenderStorage` ?????? Graph?Storage ?? RID ??????? Shader ?????????????Server ??????????Pipeline ??? Feature ? Pass?

Pass ?? `AddRasterPass()` ? `AddFullscreenPass()`????????????????? `DrawRequests()` / `DrawFullscreen()`????? Begin/End??? Pass ???? Server ????????UI ???? UI ????? Pass ???????????????????????????? `SetViewport()` ???

????????? `TextureCreate(TextureResource)` ??????? `TextureFree()` ?????????? TextureData ?????????????????????? Graph ???? Server ????????????????? `RenderServerVerification` ????????????

Graph ???????????????RID ????? GPU buffer ???????????????????????`ExecuteRenderGraph()` ????????????????????????????????? Pass????????????????????

??????????????????????/??????? Viewport ?????????????????????????? Pipeline ???Server ????????DebugGizmos ?????????

## Main-light shadow depth

Run only RenderGraph and main-light shadow depth checks after a Debug build:

```powershell
powershell -ExecutionPolicy Bypass -File Tests/RunShaderLifecycleVerification.ps1 -SkipBuild -RenderGraphOnly -PreviewExecutable MainLightShadowVerification.exe
```

The shadow checks cover the shared +X-forward/+Z-up convention for perspective and centered orthographic 3D views, depth endpoints and inverse reconstruction, GPU depth writes, model transforms, shader overrides, per-pass viewport sizes, ordinary draw restoration, viewport frame preparation, fixed-size shadow map lifetime, and invalid override handling. The temporary light camera still uses CameraData; its position and coverage remain provisional, so this does not validate final scene shadow coverage or lighting. RenderGraph reset restores an identity Projection; fullscreen passes also hold an identity value, and geometry without an explicitly configured view uses that default instead of reporting a missing projection.

## DebugGizmos instance rendering

`Engine` owns `m_debugGizmos`. C++ callers use `g_engine->m_debugGizmos`; world methods take a Scenario RID first, while screen text and messages take a Viewport RID. Calls run on the engine thread. A negative duration persists until cleared, zero lasts for the submitting frame, and positive durations use system frame time even while hidden.

`DebugObject` owns ordinary mesh/material resources and Instance3D RIDs, or CanvasItems attached to a per-viewport CanvasLayer. X-ray instances share geometry. Text uses the default FontResource and cached TextServer glyph textures. RenderServer has no DebugGizmos include, lifecycle call, preparation hook, or queue merge.

Viewport destruction clears its scenario and screen content before freeing the target RIDs. Code managing raw server RIDs must call `ClearScenario` / `ClearViewport` before freeing those targets. `Clear()` releases all drawing resources; `Shutdown()` also releases the service's font reference.

Run the existing harness after the Debug build:

```powershell
powershell -ExecutionPolicy Bypass -File Tests/RunShaderLifecycleVerification.ps1 -SkipBuild -PreviewExecutable ShaderLifecycleDebugGizmosPreview.exe
```

Open the dedicated interactive preview from the repository root:

```powershell
Push-Location Run
.\ShaderLifecycleDebugGizmosPreview.exe ..\Temporary\ShaderLifecycleVerification\Project --debug-gizmos-preview
Pop-Location
```

Verification on 2026-12-02:

- Debug build passed; the build reported the existing unreachable-code and CRT-library warnings.
- `DEBUG_GIZMOS: PASS`: real GPU readback covers scenario isolation and shared-world visibility, wireframe, depth modes, color interpolation, zero/positive/negative lifetimes, hidden expiry, screen/world text, message order/repacking, invalid targets, collider call sites, and target destruction. The existing shader, render graph, pipeline and Canvas checks also passed; their deliberate invalid-input diagnostics are expected.
- Desktop editor check at 100% and 125%: selection messages, camera/light gizmos and the corner axis indicator were visible; a transform handle drag changed the Inspector value, Undo restored it, and Play/Stop returned normally with game exit code 0. The original 125% setting was restored.
- The dedicated preview launched successfully. Its separate screenshot review was interrupted by the Computer Use helper; no visual acceptance is claimed for that preview. Collider geometry was checked by GPU readback rather than a desktop collision-debug toggle, which the current legacy colliders do not expose.


## 主光硬阴影 / Main light hard shadows

每个 3D viewport 保留一张 1024x1024 的 D24 阴影图。主光节点变换定位正交阴影相机，尺寸 20、near 0.1、far 100；生成深度和接收阴影共用同一份 Projection。当前仅 Opaque 请求投射阴影，不支持材质顶点变形或 alpha 裁剪投射。覆盖范围外返回完全可见。

Each 3D viewport owns a 1024x1024 D24 shadow map. The main light transform positions an orthographic shadow camera (size 20, near 0.1, far 100); generation and receiving share the same Projection. Only opaque requests cast shadows; material vertex deformation and alpha-cutout casting are not supported. Points outside coverage remain lit.

`ShadowConstants` 位于 b7，包含世界到光裁剪空间矩阵、归一化深度 bias（默认 0.0001）和有效标记。`ComputeMainLightVisibility(worldPosition)` 返回 0 或 1，只衰减主光直接漫反射和镜面反射，保留环境光与其他灯光。深度纹理以 `Texture2D<float>` 从 SRV 读取，使用最近点采样，不复制到颜色纹理。

`ShadowConstants` at b7 contains the world-to-light-clip matrix, normalized depth bias (default 0.0001), and validity flag. `ComputeMainLightVisibility(worldPosition)` returns zero or one and attenuates only the main light's direct diffuse/specular contribution. Ambient and other lights remain unchanged. The depth SRV is sampled as `Texture2D<float>` with point filtering, without a color-texture copy.

材质继续使用 t0-t15；主光阴影图使用 Pass 专用 t16，采样器复用固定 s12。`PrepareMaterial()` 和临时材质创建补齐默认纹理；`BindMaterial(material)` 只清理和绑定材质槽。Pass 通过 `SetTextureInput()` 记录输入，执行时验证资源有效且不与输出附件冲突。Pass 切换解除全部已用输入槽；材质切换保留 t16。Grid 与 main axis 使用 Transparent 队列及只读深度，不进入阴影投射列表。每个 Pass 更新屏幕尺寸及 near/far，供轴线等 Shader 使用。

Materials retain t0-t15; the pass owns shadow texture t16 and reuses fixed sampler s12. Material preparation and transient creation resolve default textures. `BindMaterial(material)` updates only material slots. Pass texture inputs are recorded with `SetTextureInput()` and checked against output attachments. Pass changes clear all used input slots, while material changes preserve t16. Editor grid/main axes use the transparent queue with read-only depth and do not cast shadows. Each pass updates screen dimensions and near/far for shaders such as the axis shader.

构建后使用已有局部入口验证；日志中故意无效输入产生的诊断属于预期结果：

After building, use the existing focused entry point. Diagnostics from deliberately invalid inputs are expected:

```powershell
powershell -ExecutionPolicy Bypass -File Tests/RunShaderLifecycleVerification.ps1 -SkipBuild -RenderGraphOnly -PreviewExecutable ShadowPreview.exe
# Open captured GPU results: binary visibility on the left, ambient + hard shadows on the right.
Push-Location Run
.\ShadowPreview.exe ..\Temporary\ShaderLifecycleVerification\Project --shadow-preview
Pop-Location
```

验证覆盖黑白遮挡、覆盖范围外、bias 自遮挡、物体移动与主光变换、无主光回退、材质及绘制顺序切换、透明接收面、多视口隔离、输入输出冲突，以及真实 grid/main axis 的队列与深度状态。全屏命令连续执行时，遗漏的材质纹理输入也必须清空。交互预览展示固定 GPU 读回结果，不提供场景编辑。

Checks cover binary occlusion, coverage bounds, bias/self-shadowing, caster motion and light transforms, missing-light fallback, material/draw-order changes, transparent receivers, viewport isolation, input/output conflicts, and actual editor grid/axis queue/depth states. Consecutive fullscreen commands must clear omitted material inputs. The interactive preview displays captured GPU results; it does not edit the scene.

2026-12-03：Debug 增量构建、D3D11 WARP Shader 验证及真实引擎 Shader/RenderGraph/材质/Canvas 回归通过。桌面检查确认编辑器 grid 与三条主轴可见，Grid 按钮可隐藏和恢复网格而保留主轴；不透明面板正确遮挡后方网格和主轴。双栏阴影预览布局及黑白/保留环境光的阴影画面已检查。右键相机漫游尚未桌面复核：当前工具不支持按住右键移动。

2026-12-03: Debug incremental build, D3D11 WARP shader checks, and real-engine Shader/RenderGraph/material/Canvas regression passed. Desktop inspection confirmed the editor grid and three main axes are visible; the Grid button hides/restores the grid while retaining the axes. An opaque panel correctly occludes grid/axis segments behind it. The two-column preview layout and binary/ambient-preserving shadow images were visually checked. Right-button camera navigation remains unverified on desktop because the current tool cannot move while holding that button.
