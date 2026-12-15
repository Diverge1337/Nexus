param([string]$GamePath, [switch]$BuildOnly)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$exe = Join-Path $root 'NexusLauncher.exe'
& cmd.exe /c ('call "' + (Join-Path $root 'compiler.bat') + '" launcher')
if ($LASTEXITCODE -ne 0) { throw 'Nexus Launcher build failed.' }
if ($BuildOnly) { $exe; return }
if ($GamePath) {
    Start-Process -FilePath $exe -ArgumentList ('"' + (Resolve-Path -LiteralPath $GamePath).Path + '"')
} else {
    Start-Process -FilePath $exe
}
