param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [switch]$Test
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$vswherePath = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'

if (-not (Test-Path -LiteralPath $vswherePath)) {
    throw 'Visual Studio Build Tools 2022 was not found.'
}

$vsRoot = & $vswherePath -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsRoot) {
    throw 'The MSVC x64 build tools were not found.'
}

$vcVars = Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat'
$buildDir = Join-Path $projectRoot 'build'
$distDir = Join-Path $projectRoot 'dist'
New-Item -ItemType Directory -Force -Path $buildDir, $distDir | Out-Null
foreach ($staleOutput in @('ChromaLite.pdb', 'ChromaLite.ilk')) {
    Remove-Item -LiteralPath (Join-Path $distDir $staleOutput) -Force -ErrorAction SilentlyContinue
}

$compileFlags = '/nologo /std:c++20 /EHsc /W4 /permissive- /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00'
if ($Configuration -eq 'Release') {
    $compileFlags += ' /O2 /MT /DNDEBUG'
} else {
    $compileFlags += ' /Od /MTd /Zi'
}

$sourceList = @(
    'src\main.cpp',
    'src\MonitorService.cpp',
    'src\PresetPack.cpp',
    'src\SimpleJson.cpp',
    'src\SettingsStore.cpp'
) -join ' '

$linkLibraries = 'd2d1.lib dwrite.lib dxva2.lib dwmapi.lib shell32.lib shlwapi.lib gdi32.lib user32.lib comctl32.lib ole32.lib advapi32.lib'
$commands = @(
    ('cd /d "{0}"' -f $projectRoot),
    'rc.exe /nologo /fo build\ChromaLite.res src\ChromaLite.rc',
    ('cl.exe {0} {1} build\ChromaLite.res /Fo:build\ /Fe:dist\ChromaLite.exe /link /SUBSYSTEM:WINDOWS /PDB:build\ChromaLite.pdb /ILK:build\ChromaLite.ilk {2}' -f $compileFlags, $sourceList, $linkLibraries)
)

if ($Test) {
    $commands += ('cl.exe {0} tests\ramp_tests.cpp build\PresetPack.obj build\SimpleJson.obj /Fo:build\ramp_tests.obj /Fe:build\ramp_tests.exe /link /SUBSYSTEM:CONSOLE' -f $compileFlags)
    $commands += 'build\ramp_tests.exe'
}

$commandLine = ('"{0}" >nul && {1}' -f $vcVars, ($commands -join ' && '))
& $env:ComSpec /d /s /c $commandLine
if ($LASTEXITCODE -ne 0) {
    throw "Build failed with exit code $LASTEXITCODE."
}

$presetDistDir = Join-Path $distDir 'presets'
$docsDistDir = Join-Path $distDir 'docs'
New-Item -ItemType Directory -Force -Path $presetDistDir | Out-Null
New-Item -ItemType Directory -Force -Path $docsDistDir | Out-Null
Copy-Item -LiteralPath (Join-Path $projectRoot 'presets\tarkov.json') -Destination (Join-Path $presetDistDir 'tarkov.json') -Force
Copy-Item -LiteralPath (Join-Path $projectRoot 'docs\preset-pack.schema.json') -Destination (Join-Path $docsDistDir 'preset-pack.schema.json') -Force
Copy-Item -LiteralPath (Join-Path $projectRoot 'LICENSE') -Destination (Join-Path $distDir 'LICENSE') -Force

Write-Host "Built $distDir\ChromaLite.exe"
