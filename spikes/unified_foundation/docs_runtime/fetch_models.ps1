# Blueberry Foundation Integration Lab - fetch and verify the Persian ASR model files (not redistributed in the ZIP).
# Usage:  powershell -ExecutionPolicy Bypass -File fetch_models.ps1                 (download from Hugging Face, pinned revision)
#         powershell -ExecutionPolicy Bypass -File fetch_models.ps1 -SourceDir D:\models   (import files you already have)
# Files are SHA-256 verified and placed in packages\repo\pkgs\ where the package catalogue expects them.
param([string]$SourceDir = "")
$ErrorActionPreference = "Stop"
$rev = "1ffa079afe0f093ce9074f1a5cebf8b7101d9813"
$files = @(
  @{ name = "shenava-rizeh-v1.5.tzf"; sha = "e04254685527e8d8a708d0cfd2e0dc18d1a589a002e9beb898057c6904dfd78a" },
  @{ name = "silero_vad.onnx";        sha = "f6f4407b41e05e277e7f5cfd9b9ae957b1dfe763c6076a934734c0b448e09b31" })
$dst = Join-Path $PSScriptRoot "packages\repo\pkgs"
if (-not (Test-Path $dst)) { throw "package repository not found at $dst" }
foreach ($f in $files) {
  $out = Join-Path $dst ("blob-" + $f.name)
  if ((Test-Path $out) -and ((Get-FileHash $out -Algorithm SHA256).Hash.ToLower() -eq $f.sha)) { "ok (already present)  $($f.name)"; continue }
  if ($SourceDir) { Copy-Item (Join-Path $SourceDir $f.name) "$out.part" -Force }
  else {
    $url = "https://huggingface.co/Reza2kn/Shenava-Rizeh-v1.5/resolve/$rev/$($f.name)"
    "downloading $url"
    Invoke-WebRequest -Uri $url -OutFile "$out.part" -UseBasicParsing
  }
  $h = (Get-FileHash "$out.part" -Algorithm SHA256).Hash.ToLower()
  if ($h -ne $f.sha) { Remove-Item "$out.part" -Force; throw "SHA-256 mismatch for $($f.name): $h (expected $($f.sha))" }
  Move-Item "$out.part" $out -Force
  "verified  $($f.name)  $h"
}
"done: start the package source (see OWNER_TESTING.txt) and install asr.fa.shenava-rizeh-v1.5"
