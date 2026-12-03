# Debug 性能定位结果（2026-12-03）

当前证据指向两个主要问题：Canvas 准备在 Debug 下有大量三角形裁剪和顶点复制；相机运动触发 Gizmo 网格刷新并反复销毁、创建 GPU 缓冲。此外，全屏绘制存在尺寸不变也重建顶点缓冲的问题。下面只给定位与修改建议，本轮没有实施引擎优化。

## 当前测量

项目为 `C:\Work\Ming\Project\ShaderTest`，编辑器模式、不进入 Play。客户区及 framebuffer 均为 1600×900，场景视图逻辑尺寸约 966.455×551.75。固定预热 5 秒，静止、平移、旋转各 20 秒，每轮一次；直接驱动相机，平移约 3 单位、旋转约 15 度往返。三轮有效基准全程失焦、没有最小化、没有附加调试器，场景、轨迹和项目 Game.dll SHA256 一致。

这里的毫秒是主线程阶段的墙钟耗时，包含驱动调用和调度等待，不是纯 CPU 执行时间或 GPU 时间。用户继续使用电脑，因此不把小幅差异解释为稳定收益。

| 原生配置 | 场景 | 帧间隔中位数 ms | P95 ms | Canvas 准备均值 ms | 节点通知及变换刷新均值 ms | Viewport 渲染均值 ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Debug | 静止 | 36.94 | 57.53 | 20.43 | 9.17 | 8.75 |
| Debug | 平移 | 48.74 | 60.37 | 19.83 | 20.59 | 8.24 |
| Debug | 旋转 | 54.13 | 66.31 | 19.65 | 26.12 | 8.15 |
| Release | 静止 | 10.15 | 13.51 | 4.09 | 0.62 | 5.31 |
| Release | 平移 | 20.46 | 25.54 | 4.19 | 10.84 | 5.30 |
| Release | 旋转 | 28.10 | 34.25 | 4.49 | 17.20 | 5.69 |

Debug、Release、关闭调试层三轮分别记录 1282、3597、1296 帧；每段首个间隔不参与统计。Canvas 准备、Viewport 渲染属于 RenderServer；渲染图执行又属于 Viewport 渲染，不能重复相加。布局刷新均值小于 0.001 ms；它不是本次主要热点。Debug 的 Present 均值约 0.13 ms，没有支持其为主要等待点的证据，但这不能排除其他位置的 GPU／驱动等待。

原生 Release 仍加载 `.ming/dotnet/bin/Debug/Game.dll`。MingSharp、MingPlugin 支持程序集跟随构建切换配置；三个场景没有创建脚本实例。因此不能将 Debug／Release 的全部差值归因于单一编译选项，具体归因以 C++ 阶段计时和调用栈为依据。

## 建议你修改的位置与顺序

### 1. 先消除同尺寸缓冲重建

[RenderBackend::DrawVertexArray](../../Code/MingEngine/Engine/Render/RenderBackend.cpp:518) 每次绘制都调用 Resize；[VertexBuffer::Resize](../../Code/MingEngine/Engine/Render/VertexBuffer.cpp:43) 无条件调用 Create，后者释放旧缓冲并调用 D3D CreateBuffer。[IndexBuffer::Resize](../../Code/MingEngine/Engine/Render/IndexBuffer.cpp:19) 同样如此。全屏三角形即使一直只有 3 个顶点，也重复走这条路径。

加深采样在静止场景直接捕捉到了 `DrawFullscreenTriangle → DrawVertexArray → Resize → Create → 驱动`，不是仅从源码推测。

建议先在已有 Resize 中处理“已有有效缓冲且尺寸相同”的情况，不增加新类。保持上传和实际绘制数量不变。若以后扩大为容量复用，需先处理 GetCount 由缓冲字节数推导绘制数量的问题，不能直接保留较大容量然后仍按容量绘制。

### 2. 相机运动时复用 Gizmo 的网格缓冲

已核实的调用链为：

`EditorNodeGizmo3D::UpdateView → EditorGizmoVisual3D::UploadGeometry → MeshResource::InitGPUResources → MeshRefresh → PrepareMeshData → CreateVertexBuffer / CreateIndexBuffer → 驱动`

[UpdateView](../../Code/MingEngine/Editor/Gizmos/EditorNodeGizmo3D.cpp:106) 的签名包含相机矩阵，因此相机运动会更新图标几何；[UploadGeometry](../../Code/MingEngine/Editor/Gizmos/GizmosShapes.cpp:18) 随后刷新网格。[PrepareMeshData](../../Code/MingEngine/Engine/Render/RenderServer.cpp:1699) 当前先释放旧顶点／索引缓冲，再创建新缓冲。旋转还触发 [ViewportAxisIndicator::RebuildVertexBuffer](../../Code/MingEngine/Editor/Gizmos/ViewportAxisIndicator.cpp:127)，进入同一网格上传路径。

96 层采样没有达到栈深上限。平移的 435 个样本中，114 个包含网格 InitGPUResources；旋转的 358 个样本中，129 个包含此路径，38 个包含轴指示器重建。这些是包含式栈命中，有重叠，不是调用次数，也不能相加当作独立耗时。

这解释了为什么移动时 Release 的节点阶段也增加约 10～17 ms：问题不仅是 Debug 的小函数开销。建议优先在现有网格刷新职责内复用同尺寸、同格式缓冲并更新数据，保留 Mesh RID 和资源生命周期契约；再考虑只在必要时更新 Gizmo 几何。预期减少资源创建路径，但具体收益要在你修改后复测。

### 3. 减少 Canvas 三角形的逐帧裁剪与复制

[PrepareCanvasItemRequests](../../Code/MingEngine/Engine/Render/RenderServer.cpp:726) 每帧为三角形命令调用 [PrepareCanvasTriangles](../../Code/MingEngine/Engine/Render/RenderServer.cpp:83)。裁剪对每个三角形建立多个 `std::array<Vertex, 8>`，逐边处理并复制整个数组；Debug 下大量进入 Vertex、Vector3 构造、赋值、析构和 JMC 检查。

加深采样的 1229 个有效样本中，378 个包含 PrepareCanvasTriangles，约 30.8%。Canvas 准备整体约 20 ms，但这个阶段还包括缓冲创建和上传，不能把 20 ms 全算给裁剪函数。

建议在已有函数中先做不改变结果的局部优化：完全在裁剪框内时走直接路径；只搬运有效顶点，避免每轮复制完整数组。再评估按绘制命令缓存裁剪结果，明确位置、裁剪框、几何变化时的失效条件。保持颜色、UV 插值和裁剪边界行为。

采样还发现 Canvas 三角形命令的缓冲创建路径。是否由重绘清理命令触发，尚未单独计数归因，不把它笼统描述成所有 Canvas 批次每帧重建。

## 已做的排除与未完成项

- 关闭 D3D 调试层后，静止／平移／旋转中位数为 36.16／48.41／53.94 ms，原基准为 36.94／48.74／54.13 ms。没有观察到移动场景的明显改善，不建议首先关闭调试层来解决此问题。
- 有效基准 D3D InfoQueue 消息为零，Output 数量始终为 1；该条为无法保存最近项目的固定警告，没有错误洪泛。
- 引擎 Clock 有 120 FPS 上限，在 Tick 中 yield 等待；帧间隔包含此等待，不能把它误记为渲染耗时。
- shader 优化诊断版触发 `Ming/ShaderCommon.hlsli(227)` 的 X3571（pow 可能输入负值），Debug 的 WARNINGS_ARE_ERRORS 使材质和场景加载失败。已主动停止该轮，未取得有效 shader 优化对照，也没有修改 shader。日志保留于 `Debug_OptimizedShaders/background_v2`。
- 主线程调用栈采样单独运行。加深采样有效样本 1229 个，暂停均值 3.71 ms、累计约 4.57 秒；采样帧耗时不用于基准。驱动只按模块和可回溯的引擎入口归因，不把最近的导出符号 `nvGetCompilerInterface` 当作真实内部函数名。
- 未取得 GPU 时间、ETW 调度证据或前台实际键鼠验收；本轮不重复尝试此前失败的 WPR。没有承诺上述修改能恢复到某个 FPS。

## 工具变化与验证

只调整现有性能测试 C++、PowerShell 入口、Python 分析及说明。没有修改正式引擎源码、构建配置或公共接口；已有工作区修改保留。Debug／Release 构建按现有任务完成，构建会复制 Run 下的执行文件和支持程序集；测试副本编译链接通过，Debug 测试链接存在 LNK4075、LNK4098 警告。

后台短试跑确认全程失焦、未最小化，平移和旋转轨迹有效。20 秒超时验证保留 158 帧、7 个已完成段并退出；焦点分组、最小化排除、各组首间隔排除的分析检查通过。没有进行桌面视觉或真实交互验收。

原始证据位于 `Temporary/ShaderTestPerformance`：三组 `*/background_v2` 是本次基准，`Debug_Baseline/background_sampled_deep` 是加深采样，`summary.json` 保存阶段和栈统计，`summary.md` 为帧统计，`frame_intervals.png` 为本次 Debug／Release 曲线。旧数据标记为 legacy-unverified，不混入本次结论；旧后台旋转没有发生，旧焦点等待、失焦重试和末尾统一写盘也解释了此前长时间没有可用结论的部分原因。

你每修改一项后，重新构建相应配置，使用 README 的后台命令并指定新的 Name；比较同一轨迹、相同程序集和尺寸下对应阶段的耗时与相机范围。缓冲修改后重点确认静止全屏绘制、相机运动和几何尺寸变化仍正确；裁剪修改后检查边界、颜色和 UV。一次只改一类问题，才能判断实际收益。
