param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$Project = 'C:\Work\Ming\Project\ShaderTest',
    [string]$Name = 'baseline',
    [double]$Seconds = 20,
    [int]$Repeats = 1,
    [switch]$Background,
    [int]$TimeoutSeconds = 120,
    [switch]$Sample,
    [switch]$Manual,
    [switch]$NoDebugLayer,
    [switch]$OptimizedShaders,
    [switch]$SkipBuild,
    [switch]$BuildOnly,
    [switch]$SkipHarnessBuild
)

$ErrorActionPreference = 'Stop'
if ($Seconds -le 0 -or $Repeats -lt 1 -or $TimeoutSeconds -lt 1 -or $Name -notmatch '^[a-zA-Z0-9_-]+$' -or ($Background -and $Manual))
{
    throw 'Seconds and repeats must be positive; Name must be a simple directory name.'
}
$workspace = Split-Path $PSScriptRoot -Parent
$variant = if ($NoDebugLayer) { 'NoDebugLayer' } elseif ($OptimizedShaders) { 'OptimizedShaders' } else { 'Baseline' }
if ($NoDebugLayer -and $OptimizedShaders)
{
    throw 'Change only one rendering factor per comparison.'
}
$buildDirectory = Join-Path $workspace ('Temporary\MingEngine_x64_' + $Configuration)
$evaluationDirectory = Join-Path $workspace ('Temporary\ShaderTestPerformance\' + $Configuration + '_' + $variant)
$output = Join-Path $evaluationDirectory $Name
$msbuild = 'C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe'
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
New-Item -ItemType Directory -Force -Path $evaluationDirectory | Out-Null
if (-not $SkipBuild)
{
    & $msbuild (Join-Path $workspace 'MingEngine.sln') /restore /m /nologo /verbosity:minimal "/property:Configuration=$Configuration" /property:Platform=x64
    if ($LASTEXITCODE -ne 0)
    {
        throw 'Engine build failed.'
    }
}

$executable = Join-Path $workspace ('Run\ShaderTestPerformance_' + $Configuration + '_' + $variant + '.exe')
if ($SkipHarnessBuild)
{
    $builtAt = (Get-Item -LiteralPath $executable).LastWriteTimeUtc
    foreach ($dependency in @($PSCommandPath, (Join-Path $PSScriptRoot 'ShaderTestPerformance.cpp'), (Join-Path $workspace "Run\MingEngine_$Configuration.exe")))
    {
        if ((Get-Item -LiteralPath $dependency).LastWriteTimeUtc -gt $builtAt)
        {
            throw "Performance executable is stale; omit -SkipHarnessBuild: $dependency"
        }
    }
}
if (-not $SkipHarnessBuild)
{
    function Replace-Once([string]$Source, [string]$Before, [string]$After)
    {
        if ([regex]::Matches($Source, [regex]::Escape($Before)).Count -ne 1)
        {
            throw ('Instrumentation anchor changed: ' + $Before)
        }
        return $Source.Replace($Before, $After)
    }

    $preamble = @'
extern void PerformanceBegin(int);
extern void PerformanceEnd(int);
#define PERF_CALL(stage, call) do { PerformanceBegin(stage); call; PerformanceEnd(stage); } while (false)

'@
    $appSource = Get-Content (Join-Path $workspace 'Code\MingEngine\Engine\Application\App.cpp') -Raw
    $appSource = Replace-Once $appSource 'm_engine->BeginFrame();' 'PERF_CALL(0, m_engine->BeginFrame());'
    $appSource = Replace-Once $appSource 'if (!m_engine->Update(deltaSeconds, [this]() { return IsQuitting(); }))' @'
PerformanceBegin(1);
    bool const updated = m_engine->Update(deltaSeconds, [this]() { return IsQuitting(); });
    PerformanceEnd(1);
    if (!updated)
'@
    $appSource = Replace-Once $appSource 'm_engine->Render();' 'PERF_CALL(2, m_engine->Render());'
    $appSource = Replace-Once $appSource 'm_engine->EndFrame();' 'PERF_CALL(3, m_engine->EndFrame());'
    $engineSource = Get-Content (Join-Path $workspace 'Code\MingEngine\Engine\Application\Engine.cpp') -Raw
    $engineSource = Replace-Once $engineSource 'm_sceneSystem->Process(deltaSeconds);' 'PERF_CALL(4, m_sceneSystem->Process(deltaSeconds));'
    $engineSource = Replace-Once $engineSource 'm_debugGizmos->PrepareRenderData();' 'PERF_CALL(5, m_debugGizmos->PrepareRenderData());'
    $engineSource = Replace-Once $engineSource 'm_renderServer->Render();' 'PERF_CALL(6, m_renderServer->Render());'
    $backendSource = Get-Content (Join-Path $workspace 'Code\MingEngine\Engine\Render\RenderBackend.cpp') -Raw
    $backendSource = Replace-Once $backendSource '#pragma region Startup: Get back buffer texture' "#pragma region Startup: Get back buffer texture`r`nPerformanceDevice(m_d3dDevice);"
    $backendSource = Replace-Once $backendSource 'hr = m_d3dSwapChain->Present(0, 0);' 'PERF_CALL(7, hr = m_d3dSwapChain->Present(0, 0));'
    if ($NoDebugLayer)
    {
        $backendSource = Replace-Once $backendSource 'deviceFlags |= D3D11_CREATE_DEVICE_DEBUG;' 'deviceFlags |= 0;'
    }
    if ($OptimizedShaders)
    {
        $backendSource = Replace-Once $backendSource 'shaderFlags = D3DCOMPILE_DEBUG;' 'shaderFlags = D3DCOMPILE_OPTIMIZATION_LEVEL3;'
        $backendSource = Replace-Once $backendSource 'shaderFlags |= D3DCOMPILE_SKIP_OPTIMIZATION;' ''
    }
    $windowSource = Get-Content (Join-Path $workspace 'Code\MingEngine\Engine\Window\WindowSystem.cpp') -Raw
    $windowSource = Replace-Once $windowSource 'glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);' @'
bool const performanceBackground = GetEnvironmentVariableA("MING_PERF_BACKGROUND", nullptr, 0) > 0;
    if (performanceBackground)
    {
        glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
'@
    $windowSource = Replace-Once $windowSource 'glfwMaximizeWindow(m_glfwWindow);' @'
if (performanceBackground)
    {
        glfwSetWindowSize(m_glfwWindow, 1600, 900);
    }
    else
    {
        glfwMaximizeWindow(m_glfwWindow);
    }
'@
    $renderSource = Get-Content (Join-Path $workspace 'Code\MingEngine\Engine\Render\RenderServer.cpp') -Raw
    if ($renderSource.Contains('CanvasBatch batch;'))
    {
        $renderSource = Replace-Once $renderSource 'CanvasBatch batch;' "PerformanceBegin(8);`r`n        CanvasBatch batch;"
    }
    else
    {
        $renderSource = Replace-Once $renderSource 'for (RID layer : data->m_render2D.m_canvasLayers)' "PerformanceBegin(8);`r`n        for (RID layer : data->m_render2D.m_canvasLayers)"
    }
    $renderSource = Replace-Once $renderSource 'RenderViewport(data);' "PerformanceEnd(8);`r`n        PERF_CALL(9, RenderViewport(data));"
    $renderSource = Replace-Once $renderSource 'ExecuteRenderGraph(&m_graph);' 'PERF_CALL(10, ExecuteRenderGraph(&m_graph));'
    $treeSource = Get-Content (Join-Path $workspace 'Code\MingEngine\Scene\Core\SceneTree.cpp') -Raw
    $treeSource = Replace-Once $treeSource 'std::vector<Node*> registeredNodes = m_registeredNodes;' "PerformanceBegin(11);`r`n    std::vector<Node*> registeredNodes = m_registeredNodes;"
    $treeSource = Replace-Once $treeSource "`tFlushContainerUpdate();" "    PerformanceEnd(11);`r`n    PERF_CALL(12, FlushContainerUpdate());"
    $sources = @('App', 'Engine', 'RenderBackend', 'WindowSystem', 'RenderServer', 'SceneTree')
    $contents = @($appSource, $engineSource, $backendSource, $windowSource, $renderSource, $treeSource)
    for ($i = 0; $i -lt $sources.Count; ++$i)
    {
        $deviceDeclaration = "struct ID3D11Device; extern void PerformanceDevice(ID3D11Device*);`r`n"
        Set-Content -LiteralPath (Join-Path $evaluationDirectory ($sources[$i] + '.cpp')) -Value ($preamble + $deviceDeclaration + $contents[$i]) -Encoding UTF8
    }

    $activeObjects = ((Get-Content (Join-Path $buildDirectory 'MingEngine.tlog\link.command.1.tlog') -TotalCount 1).TrimStart('^')).Split('|')
    $objects = $activeObjects | ForEach-Object { Get-Item -LiteralPath $_ } |
        Where-Object { $_.Name -notin @('Main_Windows.obj', 'App.obj', 'Engine.obj', 'RenderBackend.obj', 'WindowSystem.obj', 'RenderServer.obj', 'SceneTree.obj') } |
        ForEach-Object { '"' + $_.FullName + '"' }
    $customObjects = @('ShaderTestPerformance', 'App', 'Engine', 'RenderBackend', 'WindowSystem', 'RenderServer', 'SceneTree') |
        ForEach-Object { '"' + (Join-Path $evaluationDirectory ($_ + '.obj')) + '"' }
    $linkArguments = @(
        '/NOLOGO', '/DEBUG', '/SUBSYSTEM:CONSOLE', '/MACHINE:X64', '/INCREMENTAL:NO',
        ('/OUT:"' + $executable + '"'),
        ('/PDB:"' + (Join-Path $evaluationDirectory 'ShaderTestPerformance.pdb') + '"'),
        ('/IMPLIB:"' + (Join-Path $evaluationDirectory 'ShaderTestPerformance.lib') + '"'),
        ('/LIBPATH:"' + (Join-Path $workspace 'Code') + '"'),
        ('/LIBPATH:"' + (Join-Path $workspace 'Code\ThirdParty\JoltPhysics') + '"'),
        'kernel32.lib', 'user32.lib', 'gdi32.lib', 'winspool.lib', 'comdlg32.lib',
        'advapi32.lib', 'shell32.lib', 'ole32.lib', 'oleaut32.lib', 'uuid.lib',
        'odbc32.lib', 'odbccp32.lib', 'dbghelp.lib'
    ) + $customObjects + $objects
    $responsePath = Join-Path $evaluationDirectory 'link.rsp'
    Set-Content -LiteralPath $responsePath -Value $linkArguments -Encoding UTF8
    $flags = if ($Configuration -eq 'Debug') { '/MDd /ZI /Od /RTC1 /JMC /D_DEBUG' } else { '/MD /Zi /O2 /GL /DNDEBUG' }
    $flags += ' /D_UNICODE /DUNICODE /sdl /permissive- /Zc:inline'
    $compileSources = '"' + (Join-Path $PSScriptRoot 'ShaderTestPerformance.cpp') + '"'
    foreach ($source in $sources)
    {
        $compileSources += ' "' + (Join-Path $evaluationDirectory ($source + '.cpp')) + '"'
    }
    $compileCommand = 'call "{0}" -vcvars_ver=14.44 >nul && cl /nologo /EHsc /std:c++17 {1} /I"{2}" /c {3} /Fo"{4}\\" /Fd"{5}" && link @"{6}"' -f `
        $vcvars, $flags, (Join-Path $workspace 'Code'), $compileSources, $evaluationDirectory, `
        (Join-Path $evaluationDirectory 'compile.pdb'), $responsePath
    & $env:ComSpec /d /c $compileCommand
    if ($LASTEXITCODE -ne 0)
    {
        throw 'Performance harness compile or link failed.'
    }
}
if ($BuildOnly)
{
    return
}
if (Test-Path -LiteralPath $output)
{
    throw ('Output already exists; choose a new Name: ' + $output)
}
$arguments = @($Project, $output, $Seconds, $Repeats, [int]$Sample.IsPresent,
    $(if ($Manual) { 'manual' } else { 'auto' }), $(if ($Background) { 'background' } else { 'foreground' }))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$assembly = Join-Path $Project '.ming\dotnet\bin\Debug\Game.dll'
@{
    configuration = $Configuration; variant = $variant; background = $Background.IsPresent
    sampled = $Sample.IsPresent; seconds = $Seconds; repeats = $Repeats; project = $Project
    started_utc = [DateTime]::UtcNow.ToString('o'); timeout_seconds = $TimeoutSeconds
    executable_sha256 = (Get-FileHash -LiteralPath $executable -Algorithm SHA256).Hash
    harness_source_sha256 = (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'ShaderTestPerformance.cpp') -Algorithm SHA256).Hash
    runner_sha256 = (Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash
    engine_sha256 = (Get-FileHash -LiteralPath (Join-Path $workspace "Run\MingEngine_$Configuration.exe") -Algorithm SHA256).Hash
    assembly_sha256 = $(if (Test-Path -LiteralPath $assembly) { (Get-FileHash -LiteralPath $assembly -Algorithm SHA256).Hash } else { 'missing' })
    managed_api_sha256 = (Get-FileHash -LiteralPath (Join-Path $workspace 'Run\MingSharp\Api\MingSharp.dll') -Algorithm SHA256).Hash
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'run.json') -Encoding UTF8
$quotedArguments = $arguments | ForEach-Object { '"' + $_ + '"' }
$previousBackground = $env:MING_PERF_BACKGROUND
try
{
    if ($Background)
    {
        $env:MING_PERF_BACKGROUND = '1'
    }
    else
    {
        $env:MING_PERF_BACKGROUND = $null
    }
    $process = Start-Process -FilePath $executable -ArgumentList $quotedArguments -WorkingDirectory (Join-Path $workspace 'Run') `
        -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $output 'stdout.log') -RedirectStandardError (Join-Path $output 'stderr.log')
}
finally
{
    $env:MING_PERF_BACKGROUND = $previousBackground
}
$null = $process.Handle
$runTimer = [Diagnostics.Stopwatch]::StartNew()
$printedLines = 0
while (-not $process.WaitForExit(1000))
{
    $lines = @(Get-Content -LiteralPath (Join-Path $output 'stdout.log'))
    if ($lines.Count -gt $printedLines)
    {
        $lines | Select-Object -Skip $printedLines | Write-Output
        $printedLines = $lines.Count
    }
    if ($runTimer.Elapsed.TotalSeconds -ge $TimeoutSeconds)
    {
        Stop-Process -Id $process.Id -Force -ErrorAction Stop
        $samplerFile = Join-Path $output 'sampler.pid'
        if (Test-Path -LiteralPath $samplerFile)
        {
            $childID = [int](Get-Content -LiteralPath $samplerFile -TotalCount 1)
            Stop-Process -Id $childID -Force -ErrorAction SilentlyContinue
        }
        Set-Content -LiteralPath (Join-Path $output 'timeout.txt') -Value "Stopped after $TimeoutSeconds seconds; completed phases remain in frames.csv."
        throw "Performance capture timed out. Evidence: $output"
    }
}
Get-Content -LiteralPath (Join-Path $output 'stdout.log')
Get-Content -LiteralPath (Join-Path $output 'stderr.log')
if ($null -eq $process.ExitCode -or $process.ExitCode -ne 0)
{
    throw ('Performance evaluation failed; exit code: ' + $process.ExitCode)
}
Write-Output ('Evidence: ' + $output)
