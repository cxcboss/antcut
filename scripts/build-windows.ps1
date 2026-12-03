[CmdletBinding()]
param(
    [string]$QtRoot = $env:QT_ROOT_DIR,
    [string]$VcpkgRoot = $env:VCPKG_INSTALLATION_ROOT,
    [switch]$Package,
    [switch]$Test
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$repo = Split-Path -Parent $PSScriptRoot
$build = Join-Path $repo 'build-windows'
$output = Join-Path $repo 'dist'
$qtDeploy = Join-Path $QtRoot 'bin\windeployqt.exe'
$toolchain = Join-Path $VcpkgRoot 'scripts\buildsystems\vcpkg.cmake'

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program exited with code $LASTEXITCODE"
    }
}

function Test-Package([string]$Archive, [string]$Work) {
    Expand-Archive -LiteralPath $Archive -DestinationPath "$Work\Unpacked"
    $packageRoot = Join-Path $Work 'Unpacked\AntCut'
    $fixture = Join-Path $Work '试剪 素材.mp4'
    $library = Join-Path $Work '试剪 资料库'
    Invoke-Checked "$packageRoot\Helpers\ffmpeg.exe" @(
        '-nostdin', '-v', 'error', '-f', 'lavfi', '-i', 'color=red:s=320x180:r=25:d=2',
        '-c:v', 'libopenh264', '-pix_fmt', 'yuv420p', $fixture
    )

    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = "$packageRoot\AntCut.exe"
    $start.WorkingDirectory = $packageRoot
    foreach ($option in @('--data-dir', $library, '--open-media', $fixture)) { $start.ArgumentList.Add($option) }
    $start.UseShellExecute = $false
    $start.RedirectStandardError = $true
    $start.Environment['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
    foreach ($key in @('QT_PLUGIN_PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_QPA_PLATFORM')) {
        $null = $start.Environment.Remove($key)
    }
    $process = [Diagnostics.Process]::Start($start)
    try {
        $until = [DateTime]::UtcNow.AddSeconds(35)
        while ([DateTime]::UtcNow -lt $until -and !$process.HasExited) {
            $process.Refresh()
            $cover = Get-ChildItem "$library\covers" -Filter '*.png' -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($cover -and (Test-Path "$library\library.sqlite3") -and $process.MainWindowHandle -ne 0) {
                Write-Output 'Unpacked app opened a real Windows window and imported Unicode media.'
                return
            }
            Start-Sleep -Milliseconds 250
        }
        if ($process.HasExited) { throw "Unpacked app exited: $($process.StandardError.ReadToEnd())" }
        throw 'Unpacked app did not create a window and import the test media.'
    } finally {
        if (!$process.HasExited) {
            $null = $process.CloseMainWindow()
            if (!$process.WaitForExit(5000)) { $process.Kill($true); $process.WaitForExit() }
        }
        $process.Dispose()
    }
}

if (!(Test-Path $qtDeploy)) { throw 'Set QT_ROOT_DIR to the Qt 6.9.3 MSVC 2022 x64 installation directory.' }
if (!(Test-Path $toolchain)) { throw 'Set VCPKG_INSTALLATION_ROOT to the vcpkg installation directory.' }

$version = [regex]::Match((Get-Content "$repo\CMakeLists.txt" -Raw), 'project\(AntCut\s+VERSION\s+([\d.]+)').Groups[1].Value
if (!$version) { throw 'Could not read the AntCut version from CMakeLists.txt.' }
$testOption = if ($Test) { 'ON' } else { 'OFF' }
Invoke-Checked "$VcpkgRoot\vcpkg.exe" @('install', 'sqlite3:x64-windows-static-md', '--classic')
Invoke-Checked cmake @(
    '-S', $repo, '-B', $build, '-A', 'x64',
    "-DCMAKE_PREFIX_PATH=$QtRoot", "-DCMAKE_TOOLCHAIN_FILE=$toolchain",
    '-DVCPKG_TARGET_TRIPLET=x64-windows-static-md', "-DBUILD_TESTING=$testOption"
)
Invoke-Checked cmake @('--build', $build, '--config', 'Release', '--parallel')
if (!$Test -and !$Package) { return }

$ffmpegTag = 'autobuild-2026-11-22-12-36'
$ffmpegName = 'ffmpeg-n8.1.3-39-g660b5aa7db-win64-lgpl-shared-8.1'
$ffmpegSha256 = 'fd6d485f1ed515b1ca30c99f934dbb4a9c18de2949d5f5c2a03b069a8420ce38'
$ffmpegUrl = "https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/$ffmpegTag/$ffmpegName.zip"
$ffmpegArchive = Join-Path $build "$ffmpegName.zip"
if (!(Test-Path $ffmpegArchive) -or (Get-FileHash $ffmpegArchive).Hash -ne $ffmpegSha256) {
    Invoke-WebRequest -Uri $ffmpegUrl -OutFile $ffmpegArchive
}
if ((Get-FileHash $ffmpegArchive).Hash -ne $ffmpegSha256) { throw 'FFmpeg archive SHA-256 mismatch.' }
$ffmpeg = Join-Path $build $ffmpegName
if (!(Test-Path "$ffmpeg\bin\ffmpeg.exe")) {
    Expand-Archive -LiteralPath $ffmpegArchive -DestinationPath $build -Force
}

if ($Test) {
    $originalPath = $env:PATH
    $env:PATH = "$QtRoot\bin;$ffmpeg\bin;$originalPath"
    try {
        $env:QT_QPA_PLATFORM = 'offscreen'
        $env:QT_QUICK_BACKEND = 'software'
        Invoke-Checked ctest @('--test-dir', $build, '-C', 'Release', '--output-on-failure')
    } finally {
        $env:PATH = $originalPath
        Remove-Item Env:QT_QPA_PLATFORM, Env:QT_QUICK_BACKEND -ErrorAction SilentlyContinue
    }
}
if (!$Package) { return }

$temp = Join-Path ([IO.Path]::GetTempPath()) ('AntCut-' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $temp 'AntCut'
$bin = Join-Path $build 'Release'
New-Item -ItemType Directory -Path $stage, "$stage\Helpers", "$stage\ThirdParty\Qt", "$stage\ThirdParty\FFmpeg", $output -Force | Out-Null
try {
    Copy-Item "$bin\AntCut.exe", "$bin\AntAssistant.exe" -Destination $stage
    foreach ($exe in @('AntCut.exe', 'AntAssistant.exe')) {
        $importLibraries = & dumpbin /nologo /dependents "$stage\$exe" | Out-String
        if ($LASTEXITCODE -ne 0) { throw "Could not inspect $exe dependencies" }
        if ($importLibraries -match '(?i)\b(?:msvcp[\d_]+d|vcruntime[\d_]+d|msvcrtd|ucrtbased)\.dll\b') {
            throw "$exe depends on the Debug Microsoft C++ runtime"
        }
    }
    Copy-Item "$repo\mac\Voices\catalog.json" -Destination (New-Item -ItemType Directory -Path "$stage\Voices").FullName
    Copy-Item "$ffmpeg\bin\ffmpeg.exe", "$ffmpeg\bin\ffprobe.exe", "$ffmpeg\bin\*.dll" -Destination "$stage\Helpers"
    Copy-Item "$repo\mac\ThirdParty\Qt\*.txt" -Destination "$stage\ThirdParty\Qt"
    @"
Qt 6.9.3
The app dynamically links Qt and loads QML modules, multimedia, and platform plugins.
https://download.qt.io/archive/qt/6.9/6.9.3/single/
https://doc.qt.io/qt-6/licenses-used-in-qt.html
"@ | Set-Content "$stage\ThirdParty\Qt\source.txt" -Encoding utf8
    Get-ChildItem $ffmpeg -File | Copy-Item -Destination "$stage\ThirdParty\FFmpeg"
    @"
FFmpeg is a separate executable and its DLLs can be found in Helpers.
Binary archive: $ffmpegUrl
SHA-256: $ffmpegSha256
FFmpeg source revision: https://github.com/FFmpeg/FFmpeg/tree/660b5aa7db
Build scripts and pinned dependency sources: https://github.com/FFmpeg-Builds/FFmpeg-Builds/tree/7f2a6b1050d302144de8366afa37a75e46f326aa
"@ | Set-Content "$stage\ThirdParty\FFmpeg\source.txt" -Encoding utf8
    Invoke-Checked $qtDeploy @('--release', '--no-translations', '--qmldir', "$repo\ui", "$stage\AntCut.exe")

    # App-local CRT avoids a separate elevated runtime installer for the portable ZIP.
    if (!$env:VCToolsRedistDir) { throw 'Activate the x64 Visual Studio 2022 developer environment before packaging.' }
    $crt = Get-ChildItem (Join-Path $env:VCToolsRedistDir 'x64') -Directory -Filter 'Microsoft.VC*.CRT' | Select-Object -First 1
    if (!$crt) { throw 'Could not find the redistributable Visual C++ x64 CRT.' }
    Copy-Item "$($crt.FullName)\*.dll" -Destination $stage

    foreach ($required in @('platforms\qwindows.dll', 'tls\qschannelbackend.dll', 'Qt6Multimedia.dll',
                            'Qt6Network.dll', 'Qt6Quick.dll', 'vcruntime140.dll')) {
        if (!(Test-Path (Join-Path $stage $required))) { throw "Package is missing $required" }
    }
    Invoke-Checked "$stage\Helpers\ffmpeg.exe" @('-hide_banner', '-h', 'encoder=libopenh264')
    $archive = Join-Path $output "AntCut_${version}_Windows-x64.zip"
    Compress-Archive -Path $stage -DestinationPath $archive -Force
    if ($Test) { Test-Package $archive $temp }
    $sha = (Get-FileHash $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    "$sha  $(Split-Path -Leaf $archive)" | Set-Content "$archive.sha256" -Encoding ascii
    Write-Output $archive
} finally {
    Remove-Item $temp -Recurse -Force
}
