[CmdletBinding()]
param(
    [string]$QtRoot = $env:QT_ROOT_DIR,
    [string]$VcpkgRoot = $env:VCPKG_INSTALLATION_ROOT,
    [switch]$Package,
    [switch]$Test,
    [switch]$RustTimeline,
    [switch]$RustTarget,
    [switch]$ReleaseValidation,
    [switch]$CandidateGate
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$repo = Split-Path -Parent $PSScriptRoot
$build = Join-Path $repo 'build-windows'
$output = Join-Path $repo 'dist'
$qtDeploy = Join-Path $QtRoot 'bin\windeployqt.exe'
$toolchain = Join-Path $VcpkgRoot 'scripts\buildsystems\vcpkg.cmake'
if ($CandidateGate) {
    if (!$Test -or !$Package -or !$RustTimeline -or !$RustTarget -or !$env:ANTCUT_GATE_STATE) {
        throw 'Candidate gate requires tests, packaging, both Rust modules and an isolated state directory'
    }
    if (Test-Path $build) { throw 'Candidate gate must start with a clean build directory' }
    if (Test-Path $output) { throw 'Candidate gate must start with a clean dist directory' }
}
# The distribution suite runs on a clean hosted Windows machine. The full
# regression and experimental candidate builds keep their own prerequisites.
if ($ReleaseValidation) {
    if (!$Test -or !$Package -or $CandidateGate -or $RustTimeline -or $RustTarget) {
        throw 'Release validation requires the standard packaged build with tests'
    }
    $releaseTests = @(
        'video_understanding','diagnostics_test','beat_draft','finish_tools','source_analysis','motion_flow',
        'audio_library_test','release_update_test','transcription_test','home_workflow',
        'mimo_style_plan','mimo_style_verify','mimo_style_starter','windows_media',
        'provider_style_dimensions_unit','replay_store_test','caption_timing_test','timeline_gap_parity',
        'native_visual_helper_protocol','windows_bundled_visual_provenance_actual','provider_request_actual'
    )
}
if ($Test) { $env:QT_QPA_FONTDIR = Join-Path $env:SystemRoot 'Fonts' }

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program exited with code $LASTEXITCODE"
    }
}

function Get-VerifiedDownload([string]$Url, [string]$Path, [string]$Sha256) {
    if (!(Test-Path $Path) -or (Get-FileHash -LiteralPath $Path).Hash -ne $Sha256) {
        Write-Host "Downloading $(Split-Path -Leaf $Path)"
        Invoke-Checked curl.exe @('--fail', '--location', '--retry', '2', '--retry-max-time', '210',
                                 '--connect-timeout', '20', '--max-time', '100', '--silent', '--show-error',
                                 '--output', $Path, $Url)
    }
    if ((Get-FileHash -LiteralPath $Path).Hash -ne $Sha256) {
        throw "SHA-256 mismatch for $Url"
    }
    Write-Host "Verified $(Split-Path -Leaf $Path)"
}

function Add-SpeechRuntime([string]$Stage) {
    $nodeName = 'node-v24.23.0-win-x64'
    $nodeArchive = Join-Path $build "$nodeName.zip"
    Get-VerifiedDownload "https://nodejs.org/dist/v24.23.0/$nodeName.zip" $nodeArchive '7f8cb5585b380e593928948c25f94dedea987f5f5a8d51fbbf3b2a1511cc8772'
    $nodeRoot = Join-Path $build $nodeName
    if (!(Test-Path "$nodeRoot/node.exe")) {
        Expand-Archive -LiteralPath $nodeArchive -DestinationPath $build -Force
    }
    Copy-Item "$nodeRoot/node.exe" "$Stage/Helpers/"
    $qwenTag = 'qwentts-2edb35f-b2-windows'
    $qwenZip = 'qwentts-2edb35f-b2-win-cpu-x64.zip'
    $qwenArchive = Join-Path $build $qwenZip
    Get-VerifiedDownload "https://github.com/Ise-Kaey/Remi-AI-Services/releases/download/$qwenTag/$qwenZip" $qwenArchive 'd464e7fc2a47b60f57caa35061893ace75ba20655e6a4a4b06c617399230ad38'
    Expand-Archive -LiteralPath $qwenArchive -DestinationPath "$Stage/Helpers/QwenVoice"
    Remove-Item -LiteralPath "$Stage/Helpers/QwenVoice/tts-server.exe"
    Copy-Item "$repo/src/assistant/windows/qwen-voice.cjs" "$Stage/Voices/"
    $adapter = (New-Item -ItemType Directory "$Stage/EdgeSpeech").FullName
    Copy-Item "$repo/mac/EdgeSpeech/package.json", "$repo/mac/EdgeSpeech/package-lock.json", "$repo/mac/EdgeSpeech/speak.cjs" $adapter
    Copy-Item "$nodeRoot/LICENSE" "$adapter/node-license.txt"
    Invoke-Checked "$nodeRoot/node.exe" @("$nodeRoot/node_modules/npm/bin/npm-cli.js", '--prefix', $adapter, 'ci', '--omit=dev', '--ignore-scripts', '--no-audit', '--no-fund')

    $motion = (New-Item -ItemType Directory "$Stage/Motion").FullName
    Copy-Item "$repo/motion/package.json", "$repo/motion/package-lock.json", "$repo/motion/composition.mjs", "$repo/motion/render.mjs", "$repo/motion/HyperFrames-LICENSE.txt" $motion
    Invoke-Checked "$nodeRoot/node.exe" @("$nodeRoot/node_modules/npm/bin/npm-cli.js", '--prefix', $motion, 'ci', '--omit=dev', '--ignore-scripts', '--no-audit', '--no-fund')
    $chromeVersion = '158.0.8127.107'
    $chromeName = 'chrome-headless-shell-win64'
    $chromeUrl = "https://storage.googleapis.com/chrome-for-testing-public/$chromeVersion/win64/$chromeName.zip"
    $chromeArchive = Join-Path $build "$chromeName-$chromeVersion.zip"
    Get-VerifiedDownload $chromeUrl $chromeArchive '8d16d67cab7cd6a45a90af8cb56446c02afad7e5d6f2e3741f026054607b7de8'
    $chromeRoot = Join-Path $build "$chromeName-$chromeVersion"
    if (!(Test-Path "$chromeRoot/$chromeName/chrome-headless-shell.exe")) {
        Expand-Archive -LiteralPath $chromeArchive -DestinationPath $chromeRoot -Force
    }
    Copy-Item "$chromeRoot/$chromeName" "$motion/browser" -Recurse
    @('https://github.com/heygen-com/hyperframes', $chromeUrl) | Set-Content "$motion/source.txt" -Encoding utf8

    $whisperUrl = 'https://github.com/ggml-org/whisper.cpp/releases/download/v1.8.3/whisper-bin-x64.zip'
    $whisperArchive = Join-Path $build 'whisper-v1.8.3-x64.zip'
    $whisperRoot = Join-Path $build 'whisper-v1.8.3-x64'
    Get-VerifiedDownload $whisperUrl $whisperArchive 'd824b1e37599f882b396e73f1ee0bfd5d0529f700314c48311dcbd00b803321d'
    Expand-Archive -LiteralPath $whisperArchive -DestinationPath $whisperRoot -Force
    $whisper = Get-ChildItem -LiteralPath $whisperRoot -Filter 'whisper-cli.exe' -File -Recurse | Select-Object -First 1
    if (!$whisper) { throw 'Missing whisper-cli.exe in the official x64 archive' }
    Copy-Item $whisper.FullName "$Stage/Helpers/"
    Get-ChildItem -LiteralPath $whisper.DirectoryName -Filter '*.dll' -File | Copy-Item -Destination "$Stage/Helpers/"
    $modelUrl = 'https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/ggml-tiny.bin'
    $model = Join-Path $build 'ggml-tiny.bin'
    Get-VerifiedDownload $modelUrl $model 'be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21'
    $modelDir = (New-Item -ItemType Directory "$Stage/models").FullName
    Copy-Item $model $modelDir
    $studySpeechUrl = 'https://huggingface.co/ggerganov/whisper.cpp/resolve/f281eb45af861ab5e5297d23694b7d46e090c02c/ggml-small-q5_1.bin'
    $studySpeechModel = Join-Path $build 'ggml-small-q5_1.bin'
    Get-VerifiedDownload $studySpeechUrl $studySpeechModel 'ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb'
    Copy-Item $studySpeechModel $modelDir
    $licenseDir = (New-Item -ItemType Directory "$Stage/ThirdParty/Whisper").FullName
    Write-Host 'Adding Whisper notices'
    Invoke-WebRequest -Uri 'https://raw.githubusercontent.com/ggml-org/whisper.cpp/v1.8.3/LICENSE' -OutFile "$licenseDir/LICENSE.txt" -TimeoutSec 30
    Get-VerifiedDownload 'https://raw.githubusercontent.com/openai/whisper/v20250625/LICENSE' "$licenseDir/model-LICENSE.txt" 'b5d65a59060e68c4ff940e1eddfa6f94b2d68fdf58ed7f4dd57721c997e35e9d'
    @($whisperUrl, $modelUrl, $studySpeechUrl, 'https://github.com/openai/whisper/blob/main/LICENSE') |
        Set-Content "$licenseDir/source.txt" -Encoding utf8

    $stemName = 'sherpa-onnx-v2.0.3-win-x64-shared-MD-Release-no-tts'
    $stemArchive = Join-Path $build "$stemName.tar.bz2"
    $stemUrl = "https://github.com/k2-fsa/sherpa-onnx/releases/download/v2.0.3/$stemName.tar.bz2"
    Get-VerifiedDownload $stemUrl $stemArchive '88adaac47d3b3fe5b341634fd17f8287340d1b99e23ba1b5a57ffc0a2a38d0bc'
    $stemRoot = Join-Path $build $stemName
    if (!(Test-Path "$stemRoot/bin/sherpa-onnx-offline-source-separation.exe")) {
        Write-Host 'Extracting the Sherpa speech runtime'
        Invoke-Checked python @('-m', 'tarfile', '-e', $stemArchive, $build)
    }
    Write-Host 'Copying the Sherpa executable and its runtime DLLs'
    $stemBin = (New-Item -ItemType Directory "$Stage/Helpers/StemSeparation").FullName
    Copy-Item "$stemRoot/bin/sherpa-onnx-offline-source-separation.exe" $stemBin
    Copy-Item "$stemRoot/bin/sherpa-onnx-offline-speaker-diarization.exe" $stemBin
    Copy-Item "$stemRoot/bin/*.dll", "$stemRoot/lib/sherpa-onnx*.dll" -Destination $stemBin
    $stemModelUrl = 'https://github.com/k2-fsa/sherpa-onnx/releases/download/source-separation-models/UVR-MDX-NET-Voc_FT.onnx'
    $stemModel = Join-Path $build 'UVR-MDX-NET-Voc_FT.onnx'
    Get-VerifiedDownload $stemModelUrl $stemModel 'e411182ce2c53541fefdcc99a8f46f2fe03978eb22038b9497c1d9d95a00fad4'
    Copy-Item $stemModel $modelDir
    $stemLicense = (New-Item -ItemType Directory "$Stage/ThirdParty/Sherpa").FullName
    Write-Host 'Adding Sherpa notices'
    Invoke-WebRequest -Uri 'https://raw.githubusercontent.com/k2-fsa/sherpa-onnx/v2.0.3/LICENSE' -OutFile "$stemLicense/LICENSE.txt" -TimeoutSec 30
    @($stemUrl, $stemModelUrl, 'https://github.com/microsoft/onnxruntime/blob/main/LICENSE') |
        Set-Content "$stemLicense/source.txt" -Encoding utf8

    $speakerPackage = 'sherpa-onnx-pyannote-segmentation-3-0'
    $speakerUrl = "https://github.com/k2-fsa/sherpa-onnx/releases/download/speaker-segmentation-models/$speakerPackage.tar.bz2"
    $embeddingUrl = 'https://github.com/k2-fsa/sherpa-onnx/releases/download/speaker-recongition-models/3dspeaker_speech_eres2net_base_sv_zh-cn_3dspeaker_16k.onnx'
    $speakerArchive = Join-Path $build "$speakerPackage.tar.bz2"
    $embedding = Join-Path $build '3dspeaker.onnx'
    Get-VerifiedDownload $speakerUrl $speakerArchive '24615ee884c897d9d2ba09bb4d30da6bb1b15e685065962db5b02e76e4996488'
    Get-VerifiedDownload $embeddingUrl $embedding 'f1ee61be04000b50392a63442e5dd9feaea7e81dddd494d3647cf1c3d88a1498'
    Invoke-Checked python @('-m', 'tarfile', '-e', $speakerArchive, $build)
    Copy-Item "$build/$speakerPackage/model.int8.onnx" "$modelDir/pyannote-speakers.onnx"
    Copy-Item $embedding $modelDir
    Copy-Item "$build/$speakerPackage/LICENSE" "$stemLicense/pyannote-LICENSE.txt"
    Get-VerifiedDownload 'https://raw.githubusercontent.com/modelscope/3D-Speaker/b6ea24f428a178c02b7ef9d6900569050448c8a1/LICENSE' "$stemLicense/3dspeaker-LICENSE.txt" 'c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4'
    @($speakerUrl, $embeddingUrl) | Add-Content "$stemLicense/source.txt" -Encoding utf8
}

function Test-Package([string]$Archive, [string]$Work) {
    Expand-Archive -LiteralPath $Archive -DestinationPath "$Work\剪辑 工作区"
    $packageRoot = Join-Path $Work '剪辑 工作区\AntCut'
    if ($CandidateGate) {
        # Before adding any test-only executables or SDK search paths.
        Invoke-Checked python @("$PSScriptRoot/windows-candidate/proof.py", 'verify-package', $Archive, $packageRoot)
    }
    $fixture = Join-Path $Work '试剪 素材.mp4'
    $library = Join-Path $Work '试剪 资料库'
    Invoke-Checked "$packageRoot\Helpers\ffmpeg.exe" @(
        '-nostdin', '-v', 'error', '-f', 'lavfi', '-i', 'color=red:s=320x180:r=25:d=2',
        '-c:v', 'libopenh264', '-pix_fmt', 'yuv420p', $fixture
    )
    $spoken = Join-Path $Work 'speech.wav'
    $speechRequest = @{
        op = 'speak'
        text = 'This is a test of video editing and subtitle recognition.'
        output = $spoken
        style = @{ voicePreset = 'system' }
    } | ConvertTo-Json -Compress
    $speech = $speechRequest | & "$packageRoot\AntAssistant.exe" | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or $speech.error -or $speech.durationMs -lt 1000 -or !(Test-Path $spoken)) {
        throw "Packaged Windows speech synthesis failed: $($speech.error)"
    }
    $assistant = "$packageRoot/AntAssistant.exe"
    $install = '{"op":"installVoiceModel"}' | & $assistant | ConvertFrom-Json
    if (!$install.installed -or $install.error) { throw "Qwen model install failed: $($install.error)" }
    $status = '{"op":"voiceModelStatus"}' | & $assistant | ConvertFrom-Json
    if (!$status.installed) { throw 'The Qwen installation did not survive a helper restart' }
    $clonePath = Join-Path $Work '参考克隆.wav'
    $cloneRequest = @{
        op = 'speak'; text = '欢迎来听这段配音。'; output = $clonePath
        style = @{ voicePreset = 'reference'; features = @{
            referenceAudio = $spoken; referenceText = 'This is a test of video editing and subtitle recognition.'
        }}
    }
    $clone = $cloneRequest | ConvertTo-Json -Depth 5 -Compress | & $assistant | ConvertFrom-Json
    if ($clone.error -or $clone.source -ne '本地 Qwen3-TTS' -or $clone.durationMs -lt 400 -or
        $clone.usage.remoteRequests -ne 0 -or !(Test-Path -LiteralPath $clonePath)) {
        throw "Packaged offline Qwen voice cloning failed: $($clone.error)"
    }
    $cloneRequest.style.features.referenceAudio = "$Work/missing.wav"
    $missing = $cloneRequest | ConvertTo-Json -Depth 5 -Compress | & $assistant | ConvertFrom-Json
    if (!$missing.error) { throw 'Missing Qwen reference silently produced a voice' }
    Write-Output "Packaged Qwen3-TTS generated $($clone.durationMs) ms with a local reference recording."
    # Run the real editor commands against the helpers and catalog in the unpacked ZIP.
    Copy-Item "$build/Release/windows_media.exe" "$packageRoot/windows_media.exe"
    try {
        Invoke-Checked "$packageRoot/windows_media.exe" @('--packaged-audio', $spoken)
    } finally {
        Remove-Item -LiteralPath "$packageRoot/windows_media.exe"
    }
    $speech16 = Join-Path $Work 'speech16.wav'
    $transcript = Join-Path $Work 'transcript'
    Invoke-Checked "$packageRoot\Helpers\ffmpeg.exe" @('-nostdin', '-v', 'error', '-i', $spoken, '-ar', '16000', '-ac', '1', $speech16)
    Push-Location "$packageRoot/models"
    try {
        Invoke-Checked "$packageRoot\Helpers\whisper-cli.exe" @('-m', 'ggml-tiny.bin', '-f', $speech16, '-l', 'en', '-ng', '-oj', '-of', $transcript)
    } finally { Pop-Location }
    $cues = (Get-Content "$transcript.json" -Raw | ConvertFrom-Json).transcription
    if (!($cues | Where-Object { $_.text.Trim() })) { throw 'Packaged Whisper produced no transcript' }
    $stemOutput = (New-Item -ItemType Directory (Join-Path $Work '人声 分离')).FullName
    $stemRequest = @{
        op = 'separateVocals'
        path = $spoken
        durationMs = [int]$speech.durationMs
        keep = 'both'
        outputDir = $stemOutput
    } | ConvertTo-Json -Compress
    $stems = $stemRequest | & "$packageRoot\AntAssistant.exe" | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or $stems.error -or !$stems.frames -or
        !(Test-Path "$stemOutput\vocals.m4a") -or !(Test-Path "$stemOutput\backing.m4a")) {
        throw "Packaged Windows stem separation failed: $($stems.error)"
    }
    Write-Output 'Windows SAPI, offline Whisper and UVR ran from the unpacked ZIP.'

    foreach ($mode in @('overlay', 'insert')) {
        $motionWork = (New-Item -ItemType Directory (Join-Path $Work "motion-$mode")).FullName
        $motionRequest = Join-Path $motionWork 'request.json'
        $ext = if ($mode -eq 'overlay') { 'mov' } else { 'mp4' }
        $motionVideo = Join-Path $motionWork "动效.$ext"
        @{
            ffmpeg = "$packageRoot\Helpers\ffmpeg.exe"
            chrome = "$packageRoot\Motion\browser\chrome-headless-shell.exe"
            width = 320; height = 180; frames = 48; fps = 30
            spec = @{
                kind = 'bars'; title = '测试图表'; subtitle = ''; theme = 'technical'
                placement = 'left'; animation = 'rise'; unit = ''; mode = $mode
                items = @(@{ label = '甲'; value = 3 }, @{ label = '乙'; value = 5 })
            }
        } | ConvertTo-Json -Depth 6 -Compress | Set-Content -LiteralPath $motionRequest -Encoding utf8NoBOM
        Invoke-Checked "$packageRoot\Helpers\node.exe" @("$packageRoot\Motion\render.mjs", $motionRequest, $motionVideo)
        $stream = & "$packageRoot\Helpers\ffprobe.exe" -v error -select_streams v:0 -show_streams -of json $motionVideo | ConvertFrom-Json
        if ($LASTEXITCODE -ne 0 -or $stream.streams[0].nb_frames -ne '48' -or
            ($mode -eq 'overlay' -and $stream.streams[0].pix_fmt -notlike 'yuva*') -or
            ($mode -eq 'insert' -and $stream.streams[0].codec_name -ne 'h264')) {
            throw "Packaged HyperFrames rendered unexpected $mode video"
        }
    }
    Write-Output 'Packaged HyperFrames rendered both translucent graphics and standalone video with pinned Chrome and FFmpeg.'
    $originalPath = $env:PATH
    $env:PATH = "$QtRoot\bin;$packageRoot\Helpers;$originalPath"
    $env:ANT_MOTION_RUNTIME = "$packageRoot\Motion"
    $env:QT_QPA_PLATFORM = 'offscreen'
    try {
        $previousImports = $env:QML_IMPORT_PATH
        $env:QML_IMPORT_PATH = "$QtRoot/qml"
        $env:ANTCUT_ASR_UI_SAMPLE = $spoken
        $env:QT_QUICK_BACKEND = 'software'
        Copy-Item "$build/Release/inspector_ui.exe" "$packageRoot/inspector_ui.exe"
        Invoke-Checked "$packageRoot/inspector_ui.exe" @('-input', "$repo/tests/inspector_ui/tst_transcription.qml",
            'TimelineTranscription::test_oneClickVideoAndNarration', '-o', "$Work/caption-click.txt,txt")
        $captionClick = Get-Content -LiteralPath "$Work/caption-click.txt" -Raw -Encoding utf8
        if ($captionClick -notmatch 'PASS\s*:\s*.*test_oneClickVideoAndNarration') { throw "Timed caption button did not pass: $captionClick" }
        Write-Output 'Clicked the timeline caption button, recognized video and offset narration, and verified cue times, undo and redo.'
        $checks = [ordered]@{
            multiselect = @()
            bulk_properties = @()
            cut_motion_properties = @()
            stickers = @()
            workbench = @()
            shot_search = @()
            preview_modes = @('PreviewModes::test_importedMaterialCategories', 'PreviewModes::test_doubleClickPreview')
            edit_motion = @('CommittedEditMotion::test_anchoredZoomAndEndSnap')
            chat_presentation = @('ChatPresentation::test_sendKeepsRejectedDraftAndPreventsDuplicate', 'ChatPresentation::test_stopDuringDispatch',
                'ChatPresentation::test_assistantShortcutFocus', 'ChatPresentation::test_continuousPanels',
                'ChatPresentation::test_filmUncutTimeline', 'ChatPresentation::test_filmPreserveNoEdits',
                'ChatPresentation::test_filmSingleFrameRetry')
        }
        foreach ($suite in $checks.Keys) {
            $report = "$Work/inspector-$suite.txt"
            $cases = $checks[$suite]
            & "$packageRoot/inspector_ui.exe" -input "$repo/tests/inspector_ui/tst_$suite.qml" @cases -o "$report,txt"
            $code = $LASTEXITCODE
            $result = Get-Content -LiteralPath $report -Raw -Encoding utf8
            Write-Output $result
            if ($code -ne 0 -or $result -notmatch '0 failed, 0 skipped' -or $result -notmatch 'PASS\s*:\s*.*::test_') {
                throw "Inspector interaction suite failed: $suite ($code)"
            }
        }
        if ($RustTarget) {
            $report = "$Work/inspector-local-target.txt"
            Invoke-Checked "$packageRoot/inspector_ui.exe" @('-input', "$repo/tests/ux_target/tst_local_target.qml", '-o', "$report,txt")
            $result = Get-Content -LiteralPath $report -Raw -Encoding utf8
            Write-Output $result
            if ($result -notmatch '0 failed, 0 skipped' -or $result -notmatch 'STALE_SNAPSHOT_NO_WRITE') {
                throw 'Packaged target/race UI gate failed.'
            }
        }
        if ($CandidateGate) {
            # QuickTest is a test-only SDK dependency. Unlike the separate clean-PATH AntCut smoke,
            # these exercise the actual Studio/Qt application code via a test executable.
            Copy-Item "$build/Release/candidate_project_restart.exe" "$packageRoot/candidate_project_restart.exe"
            Invoke-Checked python @("$PSScriptRoot/windows-candidate/proof.py", "cold-project", "$packageRoot/candidate_project_restart.exe")
            $env:ANTCUT_PACKAGED_ROOT = $packageRoot
            $env:ANTCUT_GATE_FAULT_HELPER = "$build/Release/candidate_malformed_manager.exe"
            try {
                Invoke-Checked ctest @('--test-dir',$build,'-C','Release','-L','^candidate-package$','--no-tests=error',
                    '--output-on-failure','--output-junit',"$env:ANTCUT_GATE_STATE/evidence/packaged-junit.xml")
            } finally { Remove-Item Env:ANTCUT_PACKAGED_ROOT,Env:ANTCUT_GATE_FAULT_HELPER -ErrorAction SilentlyContinue }
        }
        # Local vision model files and Node ship alongside the editor in the ZIP.
        Copy-Item "$build/Release/shot_search.exe" "$packageRoot/shot_search.exe"
        Invoke-Checked "$packageRoot/shot_search.exe" @()
        Invoke-Checked "$build\Release\motion_flow.exe" @()
    } finally {
        $env:PATH = $originalPath
        $env:QML_IMPORT_PATH = $previousImports
        Remove-Item Env:ANT_MOTION_RUNTIME, Env:QT_QPA_PLATFORM, Env:ANTCUT_ASR_UI_SAMPLE, Env:QT_QUICK_BACKEND -ErrorAction SilentlyContinue
    }

    Invoke-Checked "$packageRoot/Helpers/node.exe" @("$repo/tests/windows_vision_launcher.cjs", "$packageRoot/LocalVision/ollama.cjs")
    $failures = @()
    foreach ($script in @('windows_localplan.py', 'windows_official_cli.py', 'windows_local_vision.py', 'windows_cloud_audio_learning.py')) {
        try { Invoke-Checked python @("$repo/tests/$script", $assistant) }
        catch {
            $failures += $script
            Write-Warning "$script failed: $_"
        }
    }
    if ($RustTarget) {
        foreach ($script in @('contract.py', 'extended_contract.py', 'blind_phase1.py', 'extended.py')) {
            Invoke-Checked python @("$repo/rust/antcut-target/qa/$script", $assistant)
        }
    }
    if ($CandidateGate) {
        Invoke-Checked python @("$repo/rust/antcut-target/qa/project_manager.py", $assistant)
        Invoke-Checked python @("$repo/scripts/windows-candidate/manager-contract.py", $assistant)
    }
    if ($failures.Count) { throw ("Packaged assistant checks failed: " + ($failures -join ', ')) }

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
        $imported = $false
        $until = [DateTime]::UtcNow.AddSeconds(35)
        while ([DateTime]::UtcNow -lt $until -and !$process.HasExited) {
            $process.Refresh()
            $cover = Get-ChildItem "$library\covers" -Filter '*.png' -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($cover -and (Test-Path "$library\library.sqlite3") -and $process.MainWindowHandle -ne 0) {
                Write-Output 'Unpacked app opened a real Windows window and imported Unicode media.'
                $imported = $true
                break
            }
            Start-Sleep -Milliseconds 250
        }
        if (!$imported) {
            if ($process.HasExited) { throw "Unpacked app exited: $($process.StandardError.ReadToEnd())" }
            throw 'Unpacked app did not create a window and import the test media.'
        }
    } finally {
        if (!$process.HasExited) {
            $null = $process.CloseMainWindow()
            if (!$process.WaitForExit(5000)) { $process.Kill($true); $process.WaitForExit() }
        }
        $process.Dispose()
    }
    $start.ArgumentList.Clear()
    $start.ArgumentList.Add('--data-dir')
    $start.ArgumentList.Add($library)
    $process = [Diagnostics.Process]::Start($start)
    try {
        $until = [DateTime]::UtcNow.AddSeconds(35)
        while ([DateTime]::UtcNow -lt $until -and !$process.HasExited) {
            $process.Refresh()
            if ($process.MainWindowHandle -ne 0) {
                if ($process.MainWindowTitle -ne '项目文件 · 剪辑蚁') {
                    throw "Expected the project manager on startup, got '$($process.MainWindowTitle)'."
                }
                Write-Output 'Unpacked app reopened the project manager with an existing draft.'
                return
            }
            Start-Sleep -Milliseconds 250
        }
        throw 'Unpacked app did not open the project manager on relaunch.'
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
$rustTimelineOption = if ($RustTimeline) { 'ON' } else { 'OFF' }
$rustTargetOption = if ($RustTarget) { 'ON' } else { 'OFF' }
$testOption = if ($Test) { 'ON' } else { 'OFF' }
Invoke-Checked "$VcpkgRoot\vcpkg.exe" @('install', 'sqlite3:x64-windows-static-md', '--classic')
$configuration = @(
    '-S', $repo, '-B', $build, '-A', 'x64',
    "-DCMAKE_PREFIX_PATH=$QtRoot", "-DCMAKE_TOOLCHAIN_FILE=$toolchain",
    '-DVCPKG_TARGET_TRIPLET=x64-windows-static-md', "-DBUILD_TESTING=$testOption",
    "-DANTCUT_RUST_TIMELINE=$rustTimelineOption", "-DANTCUT_TARGET_PILOT=$rustTargetOption"
)
if ($CandidateGate) { $configuration += "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=$repo/cmake/WindowsCandidateEvidence.cmake" }
Invoke-Checked cmake $configuration
$cache = Get-Content -LiteralPath "$build/CMakeCache.txt"
foreach ($expectedFlag in @("ANTCUT_RUST_TIMELINE:BOOL=$rustTimelineOption", "ANTCUT_TARGET_PILOT:BOOL=$rustTargetOption")) {
    if ($cache -notcontains $expectedFlag) { throw "Unexpected Rust build flag: $expectedFlag" }
    Write-Output $expectedFlag
}
$buildArgs = @('--build', $build, '--config', 'Release', '--parallel')
if ($ReleaseValidation) {
    $buildArgs += @('--target', 'AntCut', 'inspector_ui', 'shot_search', 'chat_routing')
    $buildArgs += @($releaseTests | Where-Object { $_ -notlike 'mimo_style_*' -and $_ -notin @('native_visual_helper_protocol','windows_bundled_visual_provenance_actual') })
}
Invoke-Checked cmake $buildArgs
if (!$Test -and !$Package) { return }

# Upstream retains month-end archives for two years and other daily archives for only 14 days.
$ffmpegTag = 'autobuild-2026-11-30-12-45'
$ffmpegName = 'ffmpeg-n8.1.3-1018-g945159fc5b-win64-lgpl-shared-8.1'
$ffmpegSha256 = 'ee25bbe9f737686b2184ff119cada3f3db3371e73d9a5839c63feaee84537d4e'
$ffmpegUrl = "https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/$ffmpegTag/$ffmpegName.zip"
$ffmpegArchive = Join-Path $build "$ffmpegName.zip"
Get-VerifiedDownload $ffmpegUrl $ffmpegArchive $ffmpegSha256
$ffmpeg = Join-Path $build $ffmpegName
if (!(Test-Path "$ffmpeg\bin\ffmpeg.exe")) {
    Expand-Archive -LiteralPath $ffmpegArchive -DestinationPath $build -Force
}

function Test-CompiledNative([string]$RuntimeRoot = "") {
    $originalPath = $env:PATH
    $speechEnvironment = @{}
    foreach ($name in @('ANT_WHISPER_CLI','ANT_SOURCE_WHISPER_MODEL','ANT_WHISPER_MODEL')) {
        $speechEnvironment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
    }
    $visionDestination = Join-Path $build "Release/LocalVision"
    $installedVisionForTest = $false
    try {
        if ($RuntimeRoot) {
            # These are the actual production Node + WASM/OCR + pinned model files,
            # already staged by Add-LocalVisionRuntime, not a simulated provider.
            $sourceVision = Join-Path $RuntimeRoot "LocalVision"
            $node = Join-Path $RuntimeRoot "Helpers/node.exe"
            if (!(Test-Path -LiteralPath $node -PathType Leaf) -or !(Test-Path -LiteralPath "$sourceVision/observe.cjs" -PathType Leaf)) {
                throw "Missing real staged LocalVision runtime"
            }
            if (Test-Path -LiteralPath $visionDestination) {
                throw "Native candidate test directory already contains LocalVision; use a clean build"
            }
            $installedVisionForTest = $true # destination was proved absent; also clean a partial copy on failure
            Copy-Item -LiteralPath $sourceVision -Destination $visionDestination -Recurse -ErrorAction Stop
            foreach ($file in @("observe.cjs","squeezenet.onnx","eng.traineddata","chi_sim.traineddata","imagenet_classes.txt","package-lock.json")) {
                $originalHash = (Get-FileHash -LiteralPath "$sourceVision/$file").Hash
                $testHash = (Get-FileHash -LiteralPath "$visionDestination/$file").Hash
                if ($originalHash -ne $testHash) { throw "Native test visual runtime hash differs: $file" }
                Write-Output "CTEST_REAL_LOCALVISION $file $testHash"
            }
            # Native ASR must use the real staged production files. Do not
            # accidentally pick an unrelated dev-installed model/CLI through PATH.
            $whisperCli = Join-Path $RuntimeRoot 'Helpers/whisper-cli.exe'
            $smallModel = Join-Path $RuntimeRoot 'models/ggml-small-q5_1.bin'
            $tinyModel = Join-Path $RuntimeRoot 'models/ggml-tiny.bin'
            $speechFiles = @(
                @($whisperCli, ''),
                @($smallModel, 'ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb'),
                @($tinyModel, 'be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21')
            )
            foreach ($item in $speechFiles) {
                if (!(Test-Path -LiteralPath $item[0] -PathType Leaf) -or (Get-Item -LiteralPath $item[0]).Length -le 0) {
                    throw "Missing real staged speech runtime: $(Split-Path $item[0] -Leaf)"
                }
                $hash = (Get-FileHash -LiteralPath $item[0] -Algorithm SHA256).Hash.ToLowerInvariant()
                if ($item[1] -and $hash -ne $item[1]) {
                    throw "Staged speech runtime hash differs: $(Split-Path $item[0] -Leaf)"
                }
                Write-Output "CTEST_REAL_SPEECH $(Split-Path $item[0] -Leaf) $hash"
            }
            $env:ANT_WHISPER_CLI = $whisperCli
            $env:ANT_SOURCE_WHISPER_MODEL = $smallModel
            $env:ANT_WHISPER_MODEL = $tinyModel
            $env:PATH = "$QtRoot/bin;$RuntimeRoot/Helpers;$ffmpeg/bin;$originalPath"
        } else {
            $env:PATH = "$QtRoot/bin;$ffmpeg/bin;$originalPath"
        }

        $env:QT_QPA_PLATFORM = 'offscreen'
        $env:QT_QUICK_BACKEND = 'software'
        # shot_search exercises the shipped visual model and runs inside Test-Package.
        $ctestArgs = @('--test-dir', $build, '-C', 'Release', '--output-on-failure', '-E', '^shot_search$')
        if ($CandidateGate) { $ctestArgs += @('--no-tests=error','-LE','^candidate-package$','--output-junit', "$env:ANTCUT_GATE_STATE/evidence/ctest.xml") }
        if ($ReleaseValidation) {
            $ctestArgs += @('--no-tests=error','-R', ('^(' + ($releaseTests -join '|') + ')$'))
            $inventory = & ctest @ctestArgs --show-only=json-v1 | Out-String | ConvertFrom-Json
            if ($LASTEXITCODE -ne 0 -or (Compare-Object $releaseTests $inventory.tests.name)) {
                throw 'Windows distribution test inventory mismatch'
            }
        }
        Invoke-Checked ctest $ctestArgs
    } finally {
        $env:PATH = $originalPath
        foreach ($name in $speechEnvironment.Keys) {
            # PowerShell can coerce a missing string to an empty environment override.
            if ($null -eq $speechEnvironment[$name]) {
                Remove-Item -LiteralPath "Env:$name" -ErrorAction SilentlyContinue
            } else {
                [Environment]::SetEnvironmentVariable($name, $speechEnvironment[$name], 'Process')
            }
        }
        Remove-Item Env:QT_QPA_PLATFORM, Env:QT_QUICK_BACKEND -ErrorAction SilentlyContinue
        if ($installedVisionForTest -and (Test-Path -LiteralPath $visionDestination)) { Remove-Item -LiteralPath $visionDestination -Recurse -Force }
    }
}
if ($Test -and !$Package) { Test-CompiledNative }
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
    Add-SpeechRuntime $stage
    . "$PSScriptRoot/windows-local-vision.ps1"
    Add-LocalVisionRuntime $stage
    # Content-dependent native tests must run against the same real local vision
    # runtime that will ship. Do not run them against a bare helper beforehand.
    if ($Test) { Test-CompiledNative $stage }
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
FFmpeg source revision: https://github.com/FFmpeg/FFmpeg/tree/945159fc5ba05803b630b64bfe62ace6d50b85ad
Build scripts and pinned dependency sources: https://github.com/FFmpeg-Builds/FFmpeg-Builds/tree/c749f2e6531ef8ff4b83c5babe7af739d5243aa6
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
