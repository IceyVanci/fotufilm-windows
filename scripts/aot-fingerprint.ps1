# A content fingerprint of the Halide kernels' inputs. It lets build.ps1 reuse an AOT set when
# the stage headers and generator sources are identical, even though a fresh replay gives the
# files new timestamps. It does not replace the mtime gate: without a matching manifest the
# build still refuses stale kernels.
param(
  [Parameter(Mandatory = $true)][string]$Source,
  [Parameter(Mandatory = $true)][string]$AotDir,
  [switch]$Write
)
$ErrorActionPreference = 'Stop'
$Source = (Resolve-Path -LiteralPath $Source).Path.TrimEnd('\')
$halide = Join-Path $Source 'Sources\FotufilmHalide'
$files = @(Get-ChildItem -LiteralPath $halide -Recurse -File |
  Where-Object { $_.Extension -eq '.h' } | ForEach-Object { $_.FullName })
$files += (Join-Path $Source 'tools\generate_halide_ios.cpp')
$files += (Join-Path $Source 'tools\generate_halide_cpu_windows.cpp')
$lines = foreach ($file in ($files | Sort-Object)) {
  if (-not (Test-Path -LiteralPath $file)) { throw ('missing AOT input: ' + $file) }
  $rel = $file.Substring($Source.Length + 1).Replace('\', '/')
  $rel + ' ' + (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
}
$text = ($lines -join "`n") + "`n"
$sha = [System.Security.Cryptography.SHA256]::Create()
try {
  $digest = -join ($sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($text)) |
    ForEach-Object { $_.ToString('x2') })
} finally { $sha.Dispose() }
$manifest = Join-Path $AotDir 'aot-inputs.sha256'
if ($Write) {
  Set-Content -LiteralPath $manifest -Value $digest -Encoding ASCII
  Write-Host ('AOT inputs: ' + $files.Count + ' files, sha256 ' + $digest)
  exit 0
}
if (-not (Test-Path -LiteralPath $manifest)) { exit 1 }
$expected = (Get-Content -LiteralPath $manifest -Raw).Trim().ToLowerInvariant()
if ($expected -ne $digest) {
  Write-Host ('AOT input fingerprint differs: ' + $digest + ' != ' + $expected) -ForegroundColor Yellow
  exit 1
}
exit 0
