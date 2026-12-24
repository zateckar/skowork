# Collects client/models/stt from the pinned sources in client/tools/speech-sources.json, to publish a new version of the
# speech build inputs (package-speech-build-assets.ps1). Developers and the speech package use fetch-stt-models.ps1 instead.
# -ArchiveDir takes the archives from a folder, by file name, with the same size and SHA-256 checks.
param([string] $ArchiveDir)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$client = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../../client')).Path
$models = Join-Path $client 'models/stt'
$sources = Get-Content -LiteralPath (Join-Path $client 'tools/speech-sources.json') -Raw | ConvertFrom-Json
$manifest = Get-Content -LiteralPath (Join-Path $client 'tools/speech-manifest.json') -Raw | ConvertFrom-Json
if ($sources.schema -ne 1) { throw 'Unsupported speech sources' }
if ($sources.version -ne $manifest.version) { throw "Speech sources are for version $($sources.version), the manifest is version $($manifest.version)" }
$safe = '^[A-Za-z0-9_.-]+(/[A-Za-z0-9_.-]+)*$'
foreach ($source in $sources.sources) {
    if ($source.url -notmatch '^https://github\.com/[A-Za-z0-9_./-]+$' -or $source.sha256 -notmatch '^[a-f0-9]{64}$' -or [long]$source.bytes -le 0) {
        throw "Invalid speech source: $($source.url)"
    }
    foreach ($file in $source.files) {
        foreach ($path in @($file.from, $file.to)) {
            if ($path -notmatch $safe -or ($path -split '/') -contains '..') { throw "Invalid path in speech sources: $path" }
        }
    }
}
# Windows' own tar reads both .zip and .tar.bz2; another tar may come first on PATH.
$tar = Join-Path $env:SystemRoot 'System32/tar.exe'
$work = Join-Path ([IO.Path]::GetTempPath()) ('skowork-sources-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    foreach ($source in $sources.sources) {
        $name = ([string]$source.url).Split('/')[-1]
        if ($ArchiveDir) { $archive = (Resolve-Path -LiteralPath (Join-Path $ArchiveDir $name)).Path }
        else {
            $archive = Join-Path $work $name
            Write-Host "Downloading $($source.url)"
            Invoke-WebRequest -Uri $source.url -OutFile $archive -UseBasicParsing
        }
        if ((Get-Item -LiteralPath $archive).Length -ne [long]$source.bytes -or
            (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $source.sha256) {
            throw "Speech source failed size or SHA-256 verification: $name"
        }
        $unpacked = Join-Path $work 'unpacked'
        New-Item -ItemType Directory -Path $unpacked | Out-Null
        & $tar -xf $archive -C $unpacked @($source.files | ForEach-Object { [string]$_.from })
        if ($LASTEXITCODE -ne 0) { throw "Could not unpack $name" }
        foreach ($file in $source.files) {
            $destination = Join-Path $models $file.to
            New-Item -ItemType Directory -Force -Path (Split-Path $destination) | Out-Null
            Move-Item -LiteralPath (Join-Path $unpacked $file.from) -Destination $destination -Force
        }
        Remove-Item -LiteralPath $unpacked -Recurse -Force
        if (!$ArchiveDir) { Remove-Item -LiteralPath $archive -Force }
    }
} finally { Remove-Item -LiteralPath $work -Recurse -Force }
& (Join-Path $PSScriptRoot 'fetch-stt-models.ps1') -VerifyOnly
