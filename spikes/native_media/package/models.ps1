# Downloads the Phase 01A Whisper candidates with SHA-256 verification.
$ErrorActionPreference = "Stop"
$rev = "5359861c739e955e79d9a303bcbc70fb988958b1"
$models = @(
  @{ n = "ggml-base-q8_0.bin";           h = "c577b9a86e7e048a0b7eada054f4dd79a56bbfa911fbdacf900ac5b567cbb7d9" },
  @{ n = "ggml-small-q8_0.bin";          h = "49c8fb02b65e6049d5fa6c04f81f53b867b5ec9540406812c643f177317f779f" },
  @{ n = "ggml-large-v3-turbo-q5_0.bin"; h = "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2" }
)
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
foreach ($m in $models) {
  $dst = Join-Path $dir $m.n
  if ((Test-Path $dst) -and ((Get-FileHash $dst -Algorithm SHA256).Hash.ToLower() -eq $m.h)) { Write-Host "ok  $($m.n)"; continue }
  $url = "https://huggingface.co/ggerganov/whisper.cpp/resolve/$rev/$($m.n)"
  Write-Host "get $url"
  Invoke-WebRequest -Uri $url -OutFile "$dst.part" -UseBasicParsing
  $h = (Get-FileHash "$dst.part" -Algorithm SHA256).Hash.ToLower()
  if ($h -ne $m.h) { Remove-Item "$dst.part"; throw "checksum mismatch for $($m.n): $h" }
  Move-Item -Force "$dst.part" $dst
  Write-Host "ok  $($m.n)"
}
