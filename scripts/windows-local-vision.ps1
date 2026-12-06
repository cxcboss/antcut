# Called from build-windows.ps1 after Add-SpeechRuntime has installed the packaged Node runtime.
function Add-LocalVisionRuntime([string]$Stage) {
    $source = Join-Path $repo 'src/assistant/windows/vision'
    $target = (New-Item -ItemType Directory -Force "$Stage/LocalVision").FullName
    Copy-Item "$source/*.cjs", "$source/package*.json" $target
    $nodeRoot = (Get-ChildItem -LiteralPath $build -Directory -Filter 'node-v*-win-x64' |
        Where-Object { Test-Path "$($_.FullName)/node.exe" } |
        Where-Object { (Get-FileHash "$($_.FullName)/node.exe").Hash -eq (Get-FileHash "$Stage/Helpers/node.exe").Hash } |
        Select-Object -First 1).FullName
    if (!$nodeRoot) { throw 'Cannot find the packaged Node npm CLI' }
    Invoke-Checked "$Stage/Helpers/node.exe" @("$nodeRoot/node_modules/npm/bin/npm-cli.js", '--prefix', $target,
        'ci', '--omit=dev', '--ignore-scripts', '--no-audit', '--no-fund')
    # Only ship the CPU/WASM runtime used by observe.cjs. Keep package licenses and notices.
    $distDir = Join-Path $target 'node_modules/onnxruntime-web/dist'
    $needed = @('ort.wasm.min.js', 'ort-wasm-simd-threaded.mjs', 'ort-wasm-simd-threaded.wasm')
    Get-ChildItem -LiteralPath $distDir -File | Where-Object { $_.Name -notin $needed } | Remove-Item
    $tess = 'https://raw.githubusercontent.com/tesseract-ocr/tessdata_fast/87416418657359cb625c412a48b6e1d6d41c29bd'
    $sq = 'https://huggingface.co/onnxmodelzoo/squeezenet1.1-7/resolve/61e525224ad479521059f4586bcacf50ad3627ca/squeezenet1.1-7.onnx'
    $labels = 'https://raw.githubusercontent.com/pytorch/hub/c3beaae7d32fca2a23fec30aa7938ef5c9b6e5d5/imagenet_classes.txt'
    $files = @(
        @('eng.traineddata', "$tess/eng.traineddata", '7d4322bd2a7749724879683fc3912cb542f19906c83bcc1a52132556427170b2'),
        @('chi_sim.traineddata', "$tess/chi_sim.traineddata", 'a5fcb6f0db1e1d6d8522f39db4e848f05984669172e584e8d76b6b3141e1f730'),
        @('squeezenet.onnx', $sq, '1eeff551a67ae8d565ca33b572fc4b66e3ef357b0eb2863bb9ff47a918cc4088'),
        @('imagenet_classes.txt', $labels, '1f386e0d1cb6e28b9c2dac651c3dea6801e98ad1b41a14ce6bb1a093d72069f5')
    )
    foreach ($file in $files) {
        $cached = Join-Path $build $file[0]
        Get-VerifiedDownload $file[1] $cached $file[2]
        Copy-Item $cached $target
    }
    $license = (New-Item -ItemType Directory -Force "$Stage/ThirdParty/LocalVision").FullName
    Invoke-WebRequest "$tess/LICENSE" -OutFile "$license/tessdata-LICENSE.txt" -TimeoutSec 30
    Invoke-WebRequest 'https://raw.githubusercontent.com/onnx/models/main/LICENSE' -OutFile "$license/onnx-models-LICENSE.txt" -TimeoutSec 30
    Invoke-WebRequest 'https://raw.githubusercontent.com/forresti/SqueezeNet/master/LICENSE' -OutFile "$license/squeezenet-LICENSE.txt" -TimeoutSec 30
    @($sq, $labels, $tess, 'ONNX Runtime, Tesseract.js, and jpeg-js licenses are in LocalVision/node_modules.') |
        Set-Content "$license/source.txt" -Encoding utf8
}
