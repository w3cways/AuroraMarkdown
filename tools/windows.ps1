$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
$build = 'build/native-win'
$out = 'dist/native'
$name = 'AuroraMarkdown-Windows-x64'
cmake -S . -B $build -A x64 -DBUILD_TESTING=ON -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
if ($LASTEXITCODE) { throw 'Configure failed' }
cmake --build $build --config Release --parallel
if ($LASTEXITCODE) { throw 'Build failed' }
ctest --test-dir $build -C Release --output-on-failure
if ($LASTEXITCODE) { throw 'Tests failed' }

New-Item -ItemType Directory -Force -Path $out | Out-Null
$stage = Join-Path $out ([guid]::NewGuid().ToString())
$folder = Join-Path $stage $name
New-Item -ItemType Directory -Path $folder -Force | Out-Null
try {
    Copy-Item -LiteralPath "$build/Release/AuroraMarkdown.exe", 'LICENSE', 'resources/NOTICES.txt' -Destination $folder
    $archive = Join-Path $stage "$name.zip"
    Compress-Archive -LiteralPath $folder -DestinationPath $archive
    Move-Item -LiteralPath $archive -Destination (Join-Path $out "$name.zip") -Force
} finally {
    Remove-Item -LiteralPath $stage -Recurse -Force
}
