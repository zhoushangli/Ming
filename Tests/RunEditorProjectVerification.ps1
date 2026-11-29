param(
    [switch]$SkipBuild,
    [switch]$ResourcesOnly,
    [switch]$NestedInspectorOnly,
    [switch]$PreviewNestedInspector,
    [switch]$PreviewShaderParameters,
    [switch]$ShaderHintsOnly,
    [switch]$BuildOnly
)

$ErrorActionPreference = 'Stop'
$workspace = Split-Path $PSScriptRoot -Parent
$buildDirectory = Join-Path $workspace 'Temporary\MingEngine_x64_Debug'
$verificationDirectory = Join-Path $workspace 'Temporary\EditorProjectVerification'
$msbuild = 'C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe'
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
New-Item -ItemType Directory -Force -Path $verificationDirectory | Out-Null
if (-not $SkipBuild)
{
    & $msbuild (Join-Path $workspace 'MingEngine.sln') /restore /m /nologo /verbosity:minimal /property:Configuration=Debug /property:Platform=x64
    if ($LASTEXITCODE -ne 0)
    {
        throw 'Debug build failed.'
    }
}

$testObject = Join-Path $verificationDirectory 'EditorProjectVerification.obj'
$executable = Join-Path $workspace $(if ($PreviewNestedInspector) { 'Run\NestedInspectorPreview.exe' } elseif ($PreviewShaderParameters) { 'Run\ShaderParameterPreview.exe' } else { 'Run\EditorProjectVerification.exe' })
$responsePath = Join-Path $verificationDirectory 'link.rsp'
$objects = Get-ChildItem -LiteralPath $buildDirectory -Filter '*.obj' |
    Where-Object { $_.Name -notin @('Main_Windows.obj') } |
    ForEach-Object { '"' + $_.FullName + '"' }
$linkArguments = @(
    '/NOLOGO', '/DEBUG', '/SUBSYSTEM:CONSOLE', '/MACHINE:X64', '/INCREMENTAL:NO',
    ('/OUT:"' + $executable + '"'),
    ('/PDB:"' + (Join-Path $verificationDirectory 'EditorProjectVerification.pdb') + '"'),
    ('/IMPLIB:"' + (Join-Path $verificationDirectory 'EditorProjectVerification.lib') + '"'),
    ('/LIBPATH:"' + (Join-Path $workspace 'Code') + '"'),
    ('/LIBPATH:"' + (Join-Path $workspace 'Code\ThirdParty\JoltPhysics') + '"'),
    'kernel32.lib', 'user32.lib', 'gdi32.lib', 'winspool.lib', 'comdlg32.lib',
    'advapi32.lib', 'shell32.lib', 'ole32.lib', 'oleaut32.lib', 'uuid.lib',
    'odbc32.lib', 'odbccp32.lib', ('"' + $testObject + '"')
) + $objects
Set-Content -LiteralPath $responsePath -Value $linkArguments -Encoding UTF8
$compileCommand = 'call "{0}" >nul && cl /nologo /EHsc /std:c++17 /MDd /Zi /Od /D_DEBUG /I"{1}" /c "{2}" /Fo"{3}" /Fd"{4}" && link @"{5}"' -f `
    $vcvars, (Join-Path $workspace 'Code'), (Join-Path $PSScriptRoot 'EditorProjectVerification.cpp'), `
    $testObject, (Join-Path $verificationDirectory 'compile.pdb'), $responsePath
& $env:ComSpec /d /c $compileCommand
if ($LASTEXITCODE -ne 0) { throw 'Verification compile or link failed.' }

if ($BuildOnly)
{
    return
}

Push-Location (Join-Path $workspace 'Run')
try
{
    $verificationArguments = @()
    if ($NestedInspectorOnly)
    {
        $verificationArguments += '--verify-nested-inspector'
    }
    elseif ($PreviewNestedInspector)
    {
        $verificationArguments += '--preview-nested-inspector'
    }
    elseif ($ShaderHintsOnly)
    {
        $verificationArguments += '--verify-shader-hints'
    }
    elseif ($PreviewShaderParameters)
    {
        $verificationArguments += '--preview-shader-parameters'
    }
    elseif ($ResourcesOnly)
    {
        $verificationArguments += '--verify-resources'
    }
    & $executable @verificationArguments

    if ($LASTEXITCODE -ne 0)
    {
        throw ('Editor project verification failed with exit code ' + $LASTEXITCODE)
    }
}
finally
{
    Pop-Location
    if (-not $PreviewShaderParameters -and -not $PreviewNestedInspector)
    {
        Remove-Item -LiteralPath $executable -Force
    }
}
