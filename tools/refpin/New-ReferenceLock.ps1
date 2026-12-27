#requires -Version 5.1
<#
.SYNOPSIS
  Generates reference.lock.json: the machine-checkable pin of the AV2
  specification snapshot and the AVM reference-software checkout.

.DESCRIPTION
  This is the GENERATOR half of the reference-pin pair. The VERIFIER is
  tools/refpin/Test-ReferenceLock.ps1. The generated lock is reference data:
  regenerate it only when the pin legitimately changes, and never hand-edit it.

  The pin is:
    - specification: every file under spec/ (AV2 spec v1.0.0 download plus the
      AVM CTC document), recorded with byte size and SHA-256.
    - reference software: third_party/avm, pinned to the AVM v1.0.0 tag and
      its exact commit; git object identity plus a clean-worktree check is the
      integrity check.

.PARAMETER Root
  Repository root. Defaults to the parent of this script's directory.

.PARAMETER OutFile
  Output path. Defaults to <Root>/reference.lock.json.

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File tools\refpin\New-ReferenceLock.ps1
#>
[CmdletBinding()]
param(
  [string]$Root,
  [string]$OutFile
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if (-not $Root) {
  $Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
}
$Root = (Resolve-Path -LiteralPath $Root).Path
if (-not $OutFile) {
  $OutFile = Join-Path $Root 'reference.lock.json'
}

function Invoke-Git {
  param([string]$Repo, [string[]]$GitArgs)
  $out = & git -C $Repo @GitArgs 2>&1
  if ($LASTEXITCODE -ne 0) {
    throw "git -C '$Repo' $($GitArgs -join ' ') failed ($LASTEXITCODE): $out"
  }
  return ($out | Out-String).TrimEnd("`r", "`n")
}

$avmRoot = Join-Path $Root 'third_party\avm'
if (-not (Test-Path -LiteralPath (Join-Path $avmRoot '.git'))) {
  throw "Reference checkout not found at '$avmRoot'. Clone AVM v1.0.0 there first."
}

$commit = Invoke-Git -Repo $avmRoot -GitArgs @('rev-parse', 'HEAD')
$tagCommit = Invoke-Git -Repo $avmRoot -GitArgs @('rev-parse', 'v1.0.0^{commit}')
if ($commit -ne $tagCommit) {
  throw "third_party/avm HEAD ($commit) is not the v1.0.0 commit ($tagCommit)."
}
$commitDate = Invoke-Git -Repo $avmRoot -GitArgs @('show', '-s', '--format=%cI', 'HEAD')
$commitSubject = Invoke-Git -Repo $avmRoot -GitArgs @('show', '-s', '--format=%s', 'HEAD')
$originUrl = Invoke-Git -Repo $avmRoot -GitArgs @('remote', 'get-url', 'origin')
$trackedList = (Invoke-Git -Repo $avmRoot -GitArgs @('ls-files')) -split "`r?`n"
$tracked = $trackedList.Count
$status = Invoke-Git -Repo $avmRoot -GitArgs @('status', '--porcelain')
if ($status) {
  throw "third_party/avm has uncommitted changes; refusing to generate a lock for a dirty reference checkout."
}

$specRoot = Join-Path $Root 'spec'
if (-not (Test-Path -LiteralPath $specRoot)) {
  throw "Spec directory not found at '$specRoot'."
}

$files = @()
$specFull = (Resolve-Path -LiteralPath $specRoot).Path
Get-ChildItem -LiteralPath $specFull -Recurse -File | Sort-Object FullName | ForEach-Object {
  $rel = $_.FullName.Substring($Root.Length + 1) -replace '\\', '/'
  $hash = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
  $files += [ordered]@{
    path   = $rel
    bytes  = [int64]$_.Length
    sha256 = $hash
  }
}

$lock = [ordered]@{
  schema         = 'av2-cuda-refpin/1'
  project        = 'Av2_cuda 13 (AV2 encoder on Vulkan compute, RTX 30 series and newer)'
  generated_by   = 'tools/refpin/New-ReferenceLock.ps1'
  generated_utc  = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
  verified_by    = 'tools/refpin/Test-ReferenceLock.ps1'
  specification  = [ordered]@{
    name        = 'AV2 Bitstream & Decoding Process Specification'
    version     = '1.0.0'
    release     = 'Current release, 28 May 2026'
    source_url  = 'https://av2.aomedia.org/'
    release_url = 'https://av2.aomedia.org/v1.0.0/'
    local_root  = 'spec/av2_v1.0.0'
    note        = 'index.html, the dated PDF, syntax_browser.html, attachments/all_tables.h and the 245 per-table attachment headers. spec/ctc holds the AV2 CTC v9 PDF linked from the AVM v1.0.0 README.'
  }
  reference_software = [ordered]@{
    name            = 'AOMedia Video Model (AVM)'
    repository      = 'https://github.com/AOMediaCodec/avm.git'
    tag             = 'v1.0.0'
    commit          = $commit
    commit_date     = $commitDate
    commit_subject  = $commitSubject
    local_root      = 'third_party/avm'
    origin_url      = $originUrl
    tracked_files   = $tracked
    license         = 'BSD-3-Clause-Clear'
    note            = 'Shallow clone of tag v1.0.0. Upstream main has newer commits; the pin does not follow it.'
  }
  spec_files     = $files
  spec_file_count = $files.Count
  spec_total_bytes = [int64](($files | ForEach-Object { [int64]$_['bytes'] } | Measure-Object -Sum).Sum)
}

$json = $lock | ConvertTo-Json -Depth 8
$utf8NoBom = New-Object System.Text.UTF8Encoding $false
[IO.File]::WriteAllText($OutFile, $json + "`n", $utf8NoBom)

Write-Host ("WROTE {0}" -f $OutFile)
Write-Host ("SPEC_FILES {0} ({1} bytes)" -f $files.Count, $lock.spec_total_bytes)
Write-Host ("AVM {0} at commit {1} ({2} tracked files)" -f 'v1.0.0', $commit, $tracked)
