param(
    [string]$Version = "1.0.1",
    [string]$BuildDir = "",
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if (-not $BuildDir) { $BuildDir = Join-Path $RepoRoot "build" }
if (-not $OutDir) { $OutDir = Join-Path $RepoRoot "out\release" }

$DllPath = Join-Path $BuildDir "x3daudio1_7.dll"
$IniTemplate = Join-Path $RepoRoot "packaging\x3daudio1_7_spatial.ini"
$ReadmePath = Join-Path $RepoRoot "README.md"
$LicensePath = Join-Path $RepoRoot "LICENSE"
$McmRoot = Join-Path $RepoRoot "packaging\mcm\MCM"
$FomodRoot = Join-Path $RepoRoot "packaging\fomod"

foreach ($req in @($DllPath, $IniTemplate, $ReadmePath, $LicensePath, $McmRoot, $FomodRoot)) {
    if (-not (Test-Path $req)) {
        throw "Required release input missing: $req"
    }
}

# Validate FOMOD XML syntax before packaging
[xml]$fomodInfo = Get-Content -Raw -Path (Join-Path $FomodRoot "info.xml")
[xml]$fomodConfig = Get-Content -Raw -Path (Join-Path $FomodRoot "ModuleConfig.xml")
if (-not $fomodInfo.fomod.Name -or -not $fomodConfig.config.moduleName) {
    throw "Invalid FOMOD XML metadata in $FomodRoot"
}

# Verify DLL VersionInfo metadata
$verInfo = (Get-Item $DllPath).VersionInfo
if ([string]::IsNullOrWhiteSpace($verInfo.FileVersion) -or $verInfo.OriginalFilename -ne "x3daudio1_7.dll") {
    throw "x3daudio1_7.dll is missing expected VS_VERSION_INFO metadata (FileVersion='$($verInfo.FileVersion)', OriginalFilename='$($verInfo.OriginalFilename)')"
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$StageMain = Join-Path $OutDir "_stage_main"
$StageMcm = Join-Path $OutDir "_stage_mcm"
$StageFomod = Join-Path $OutDir "_stage_fomod"
foreach ($s in @($StageMain, $StageMcm, $StageFomod)) {
    if (Test-Path $s) { Remove-Item -Recurse -Force $s }
}

New-Item -ItemType Directory -Force -Path $StageMain, $StageMcm, $StageFomod | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $StageFomod "core"), (Join-Path $StageFomod "mcm") | Out-Null

# 1. All-in-One Mod Manager FOMOD package (MO2 Root Builder / Vortex Engine Injector + Optional MCM)
Copy-Item -Recurse -Path $FomodRoot -Destination $StageFomod
Copy-Item -Path $DllPath, $IniTemplate, $ReadmePath, $LicensePath -Destination (Join-Path $StageFomod "core")
Copy-Item -Recurse -Path $McmRoot -Destination (Join-Path $StageFomod "mcm")

$FomodZip = Join-Path $OutDir "fo4-spatial-audio-v$Version-fomod.zip"
if (Test-Path $FomodZip) { Remove-Item -Force $FomodZip }
Compress-Archive -Path (Join-Path $StageFomod "*") -DestinationPath $FomodZip -CompressionLevel Optimal

# 2. Manual root drop-in package (extract into game root directory next to Fallout4.exe)
Copy-Item -Path $DllPath -Destination $StageMain
Copy-Item -Path $IniTemplate -Destination $StageMain
Copy-Item -Path $ReadmePath -Destination $StageMain
Copy-Item -Path $LicensePath -Destination $StageMain

$MainZip = Join-Path $OutDir "fo4-spatial-audio-v$Version-main.zip"
if (Test-Path $MainZip) { Remove-Item -Force $MainZip }
Compress-Archive -Path (Join-Path $StageMain "*") -DestinationPath $MainZip -CompressionLevel Optimal

# 3. Standalone Optional MO2/Vortex zero-ESP MCM addon package
Copy-Item -Recurse -Path $McmRoot -Destination $StageMcm
Copy-Item -Path $LicensePath -Destination $StageMcm

$McmZip = Join-Path $OutDir "fo4-spatial-audio-v$Version-mcm-addon.zip"
if (Test-Path $McmZip) { Remove-Item -Force $McmZip }
Compress-Archive -Path (Join-Path $StageMcm "*") -DestinationPath $McmZip -CompressionLevel Optimal

# Clean staging directories
Remove-Item -Recurse -Force $StageMain, $StageMcm, $StageFomod

# 4. Generate SHA256SUMS.txt
$ChecksumsPath = Join-Path $OutDir "SHA256SUMS.txt"
$lines = foreach ($file in @($FomodZip, $MainZip, $McmZip, $DllPath)) {
    $hash = (Get-FileHash -Algorithm SHA256 -Path $file).Hash.ToLowerInvariant()
    "$hash  $(Split-Path -Leaf $file)"
}
Set-Content -Path $ChecksumsPath -Value $lines -Encoding ascii

Write-Output "Packaged v$Version release artifacts in: $OutDir"
Write-Output "  - $(Split-Path -Leaf $FomodZip) ($((Get-Item $FomodZip).Length) bytes)"
Write-Output "  - $(Split-Path -Leaf $MainZip) ($((Get-Item $MainZip).Length) bytes)"
Write-Output "  - $(Split-Path -Leaf $McmZip) ($((Get-Item $McmZip).Length) bytes)"
Write-Output "  - $(Split-Path -Leaf $ChecksumsPath)"
Write-Output "  - DLL FileVersion: $($verInfo.FileVersion) ($($verInfo.ProductName))"
