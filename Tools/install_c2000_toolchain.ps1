$ErrorActionPreference = "Stop"

$Version = "25.11.1.LTS"
$C2000WareVersion = "REL_C2000Ware_v26.02.00.00.LTS"
$Package = "ti_cgt_c2000_${Version}_windows-x64_installer.exe"
$Sha256 = "2e269e4c07cb8b6e122d3d0519efbe673478b953b02b77f0fb7c3c33c68810fa"
$DownloadRoot = "https://dr-download.ti.com/software-development/ide-configuration-compiler-or-debugger/MD-xqxJ05PLfM/${Version}"
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$ToolsDir = Join-Path $ProjectRoot ".tools"
$InstallDir = Join-Path $ToolsDir "ti-cgt-c2000_${Version}"
$C2000WareDir = Join-Path $ToolsDir "c2000ware"

if ($env:PROCESSOR_ARCHITECTURE -ne "AMD64") {
    throw "TI publishes the Windows C2000 compiler for x64 only. Detected: $env:PROCESSOR_ARCHITECTURE"
}

New-Item -ItemType Directory -Force -Path $ToolsDir | Out-Null
$Compiler = Join-Path $InstallDir "bin/cl2000.exe"
if (-not (Test-Path $Compiler -PathType Leaf)) {
    $Installer = Join-Path $ToolsDir $Package
    if (-not (Test-Path $Installer -PathType Leaf)) {
        Write-Host "Downloading TI C2000 CGT $Version ..."
        Invoke-WebRequest -Uri "$DownloadRoot/$Package" -OutFile $Installer
    }
    $ActualSha256 = (Get-FileHash -Algorithm SHA256 $Installer).Hash.ToLowerInvariant()
    if ($ActualSha256 -ne $Sha256) {
        Remove-Item -Force $Installer
        throw "SHA-256 mismatch: expected $Sha256, got $ActualSha256"
    }
    & $Installer --mode unattended --prefix $ToolsDir
    if ($LASTEXITCODE -ne 0) {
        throw "TI C2000 installer exited with code $LASTEXITCODE"
    }
}
if (-not (Test-Path $Compiler -PathType Leaf)) {
    throw "Installation finished without $Compiler"
}

if (-not (Test-Path (Join-Path $C2000WareDir "driverlib/f2837xd/driverlib") -PathType Container)) {
    if (Test-Path $C2000WareDir) {
        Remove-Item -Recurse -Force $C2000WareDir
    }
    git clone --filter=blob:none --depth 1 --sparse --branch $C2000WareVersion `
        https://github.com/TexasInstruments/c2000ware-core-sdk.git $C2000WareDir
    if ($LASTEXITCODE -ne 0) { throw "C2000Ware clone failed" }
    git -C $C2000WareDir sparse-checkout set device_support/f2837xd driverlib/f2837xd
    if ($LASTEXITCODE -ne 0) { throw "C2000Ware sparse checkout failed" }
}

Write-Host "TI C2000 tools are ready:"
Write-Host "  Compiler:  $InstallDir"
Write-Host "  C2000Ware: $C2000WareDir"
Write-Host "RTE auto-detects both from this checkout. For manual use:"
Write-Host "  `$env:C2000_CGT = '$InstallDir'"
Write-Host "  `$env:C2000WARE = '$C2000WareDir'"
