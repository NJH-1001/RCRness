# Compiles the Windows setup app around a source kit: build-setup.ps1 -Kit source-kit.zip -Out RCRness-Setup.exe
param(
    [Parameter(Mandatory = $true)][string]$Kit,
    [Parameter(Mandatory = $true)][string]$Out
)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$framework = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$kitPath = (Resolve-Path -LiteralPath $Kit).Path
$outPath = [IO.Path]::GetFullPath((Join-Path (Get-Location) $Out))
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $outPath) | Out-Null
$arguments = @('/nologo', '/target:winexe', '/platform:x64', '/optimize+', '/warn:4', '/warnaserror+',
    "/win32icon:$(Join-Path $here '..\res\icon.ico')", "/out:$outPath", "/resource:$kitPath,RCRness.SourceKit.zip")
foreach ($name in 'System', 'System.Drawing', 'System.Windows.Forms', 'System.IO.Compression', 'System.IO.Compression.FileSystem') {
    $arguments += "/reference:$(Join-Path $framework "$name.dll")"
}
& (Join-Path $framework 'csc.exe') @arguments (Join-Path $here 'RCRnessSetup.cs')
if ($LASTEXITCODE -ne 0) { throw 'Could not compile RCRness-Setup.exe.' }
Write-Host "Built $outPath"
