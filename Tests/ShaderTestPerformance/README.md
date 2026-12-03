# ShaderTest 编辑器性能评估

本入口只用于诊断。复用当前引擎对象文件，在 `Temporary/ShaderTestPerformance` 中生成 App、Engine、RenderBackend、WindowSystem、RenderServer、SceneTree 的局部计时副本；不改正式引擎源码、构建配置或公共接口。使用可见编辑器、实际场景和原有 `App::RunFrame`，不进入 Play。

## 运行

先按 `.vscode/tasks.json` 构建需要的配置，再运行：

```powershell
.\Tests\RunShaderTestPerformance.ps1 -Configuration Debug -SkipBuild -Background -Name background_v2
.\Tests\RunShaderTestPerformance.ps1 -Configuration Release -SkipBuild -Background -Name background_v2
.\Tests\RunShaderTestPerformance.ps1 -Configuration Debug -SkipBuild -SkipHarnessBuild -Background -Sample -Name background_sampled_v2
.\Tests\RunShaderTestPerformance.ps1 -Configuration Debug -SkipBuild -Background -NoDebugLayer -Name background_v2
.\Tests\RunShaderTestPerformance.ps1 -Configuration Debug -SkipBuild -Background -OptimizedShaders -Name background_v2
python .\Tests\AnalyzeShaderTestPerformance.py .\Temporary\ShaderTestPerformance
```

默认项目为 `C:\Work\Ming\Project\ShaderTest`，可通过 `-Project` 覆盖。输出目录已存在时拒绝覆盖，用 `-Name` 选择新目录。`-BuildOnly` 只准备测试程序；仅在相同源码和构建产物下使用 `-SkipHarnessBuild`，入口会拒绝明显过期的测试程序。默认一轮，每场景 20 秒，进程总超时 120 秒；超时仅停止本次测试及它记录的采样子进程，保留已写入的数据。构建时间不计入采集超时。

测试链接对象取自本次实际引擎链接记录，排除旧对象文件；编译使用本机项目 v143 对应的 MSVC 14.44，Debug 保留 `/Od /RTC1 /JMC /MDd`，Release 保留 `/O2 /GL /MD`。这是一项本机评估入口，不自动安装工具链。

## 测量约定

- 客户区固定 1600×900。`-Background` 在窗口创建与显示时禁止请求焦点，场景导入后固定预热 5 秒，失焦继续采集、不重试；窗口保持打开，不最小化。期间不编译、不截图，用户其他工作可能造成资源竞争。
- 后台每段恢复相同相机起点，清空选择；平移沿 X 轴以 4 单位／秒往返，旋转以 20 度／秒往返，每 0.75 秒换向。直接设置相机位置／朝向，不进入捕获鼠标的导航状态，不注入系统输入；不能用于判断输入处理或前台交互性能。
- 未指定 `-Background` 时保留原前台模式：连续预热 15 秒，失焦重试；平移通过 A/D 队列，旋转通过鼠标增量队列。`-Manual` 与后台模式互斥。
- `frames.csv` 保存 QPC 时间、应用帧间隔、RunFrame 耗时、四个顶层阶段、嵌套阶段、焦点、最小化状态和相机轨迹。细分阶段包括 Canvas 请求准备、Viewport 渲染、渲染图执行、节点通知与变换刷新、布局。嵌套阶段不可与顶层阶段相加。分析按焦点分组，排除最小化帧及各组首个帧间隔。
- 每段结束写盘并刷新文件，每 5 秒输出进度。`complete.txt` 仅在完整正常结束后产生；无完成标记的数据只用于诊断，不用于正式基准比较。统计为应用帧节奏，不是显示器实际呈现间隔或 GPU 执行耗时。
- `-Sample` 启动独立进程，最多采样 20 秒，按约 4–8 ms 的抖动间隔暂停并读取主线程调用栈，随后恢复；符号在采样完成后解析。它是主线程墙钟栈采样，不是系统 CPU 采样，不覆盖工作线程。`suspended_ms` 包含采样器调用栈遍历开销，采样运行与基准运行分开比较。
- `diagnostics.txt` 保存 D3D11 设备标志、InfoQueue 消息和 Output 消息数量，诊断读取发生在测量段外。
- `-NoDebugLayer` 只移除测试设备的 D3D11 debug 标志；`-OptimizedShaders` 只将测试 shader 编译改为优化模式。两项不能同时启用，正式 Debug 配置保持原样。
- `-Manual -Seconds 60 -Repeats 1 -Name manual` 保留真实输入并记录帧数据，供用户手动操作；自动场景不冒充桌面交互验收。

## 证据与限制

原始 CSV、元信息、诊断、汇总 JSON／Markdown 和帧间隔图保存在 `Temporary/ShaderTestPerformance`。`run.json` 记录原生配置、项目程序集与执行文件 SHA256、测试入口版本和采集参数；当前编辑器加载 Debug/Game.dll，即使原生配置为 Release。`smoke`、`pilot_flags`、`timeout_check` 是入口调试数据，不作为正式结论。无 run.json 的旧数据标为 legacy-unverified；前后台与采样数据分别解读。

此前本机 WPR 启动记录返回 `0xc5585011`（无法启用系统性能采样策略），本轮不重复尝试。外部 ETW CPU／线程调度／GPU／实际显示时间线尚未取得；`Present` 耗时不等于 GPU 执行耗时。后台测量不能代替前台桌面交互验收。
