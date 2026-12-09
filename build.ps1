param(
    [Parameter(Mandatory)][string]$Sdk,
    [string]$Out
)

$ErrorActionPreference = 'Stop'
$sdkRoot = (Resolve-Path -LiteralPath $Sdk).Path
$plugin = Join-Path $PSScriptRoot 'Plugins/ItemHighlighter'
$source = Join-Path $plugin 'src'
$entry = Join-Path $plugin 'ItemHighlighter.cpp'
$buildRoot = Join-Path $PSScriptRoot 'build'

$metadata = Get-Content -LiteralPath $entry -Raw
if ($metadata -notmatch 'POEFIXER_PLUGIN_INFO\(\s*"(?<id>\w+)"\s*,\s*"[^"]+"\s*,\s*"(?<version>\d+\.\d+\.\d+)"') {
    throw "Cannot read the plugin ID and version from $entry."
}
$pluginName = $Matches.id
if (!$Out) {
    $Out = Join-Path $buildRoot $Matches.version
    $objectRoot = $buildRoot
} else {
    $objectRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
}
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$outputDir = [IO.Directory]::CreateDirectory($outputPath).FullName
$objects = [IO.Directory]::CreateDirectory((Join-Path $objectRoot 'obj')).FullName

& "$PSScriptRoot/tools/embed-icon.ps1" -Directory "$plugin/resources/icons" -Output "$objects/MechanicIcons.inc"
$flags = @('/nologo', '/EHsc', '/std:c++20', '/utf-8', '/O2', '/MD', '/DNDEBUG',
           '/DNOMINMAX', '/D_CRT_SECURE_NO_WARNINGS', '/DPLUGIN_EXPORTS',
           "/I$sdkRoot", "/I$sdkRoot/imgui", "/I$source", "/I$plugin/lib", "/I$objects")
$sources = @($entry)
$sources += (Get-ChildItem -LiteralPath $source -Recurse -Filter '*.cpp' -File | Sort-Object FullName).FullName
$sources += 'imgui', 'imgui_widgets', 'imgui_tables', 'imgui_draw' | ForEach-Object { Join-Path "$sdkRoot/imgui" "$_.cpp" }

Push-Location -LiteralPath $objects
try {
    & cl.exe @flags /MP4 /LD @sources /link "/OUT:$outputDir/$pluginName.dll" /OPT:REF /OPT:ICF /INCREMENTAL:NO user32.lib imm32.lib gdi32.lib cabinet.lib crypt32.lib
    if ($LASTEXITCODE) { throw "Plugin build failed ($LASTEXITCODE)" }
    Copy-Item -LiteralPath (Join-Path $plugin 'catalog.json') -Destination $outputDir
} finally {
    Pop-Location
}
