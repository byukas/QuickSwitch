param([Parameter(Mandatory)][string]$FlowDir, [switch]$ManagedOnly)
$ErrorActionPreference='Stop'
$FlowDir=(Resolve-Path -LiteralPath $FlowDir).Path
if (!(Test-Path -LiteralPath (Join-Path $FlowDir 'Flow.Launcher.Plugin.dll'))) { throw 'Point -FlowDir at app-2.1.4' }
Push-Location $PSScriptRoot
try {
    $meta=Get-Content plugin.json -Raw | ConvertFrom-Json
    $out=Join-Path $PSScriptRoot 'out'
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    if (!$ManagedOnly) {
        g++ -Os -std=c++17 -Wall -Wextra -s -static -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -fno-rtti -fno-exceptions -shared native.cpp -o out/QuickSwitch.Native.dll -lole32 -loleaut32 -loleacc -luuid -luser32 -lshell32 -lshlwapi
        if ($LASTEXITCODE) {throw 'Native build failed'}
    }

    # Use Roslyn from PowerShell 7 with references from the actual Flow runtime.
    Add-Type -Path "$PSHOME/Microsoft.CodeAnalysis.dll"
    Add-Type -Path "$PSHOME/Microsoft.CodeAnalysis.CSharp.dll"
    $refs=[Collections.Generic.List[Microsoft.CodeAnalysis.MetadataReference]]::new()
    foreach ($lib in 'System.Private.CoreLib','System.Runtime','System.Collections','System.ComponentModel',
                      'System.ComponentModel.Primitives','System.ObjectModel','System.Threading',
                      'System.Runtime.InteropServices','System.IO.FileSystem','System.Linq','System.Threading.Tasks',
                      'Flow.Launcher.Plugin','PresentationFramework','PresentationCore','WindowsBase','netstandard') {
        $refs.Add([Microsoft.CodeAnalysis.MetadataReference]::CreateFromFile((Join-Path $FlowDir "$lib.dll")))
    }
    $code=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'Main.cs'))
    $tree=[Microsoft.CodeAnalysis.CSharp.CSharpSyntaxTree]::ParseText($code)
    $options=[Microsoft.CodeAnalysis.CSharp.CSharpCompilationOptions]::new([Microsoft.CodeAnalysis.OutputKind]::DynamicallyLinkedLibrary)
    $options=$options.WithOptimizationLevel([Microsoft.CodeAnalysis.OptimizationLevel]::Release).WithDeterministic($true)
    $assembly=[IO.Path]::GetFileNameWithoutExtension($meta.ExecuteFileName)
    $compilation=[Microsoft.CodeAnalysis.CSharp.CSharpCompilation]::Create($assembly,[Microsoft.CodeAnalysis.SyntaxTree[]]@($tree),$refs,$options)
    $stream=[IO.MemoryStream]::new()
    try {
        $emitted=$compilation.Emit($stream)
        if (!$emitted.Success) { throw ($emitted.Diagnostics -join [Environment]::NewLine) }
        [IO.File]::WriteAllBytes((Join-Path $out $meta.ExecuteFileName),$stream.ToArray())
    } finally { $stream.Dispose() }

    Copy-Item -LiteralPath plugin.json,../switch.ico -Destination $out -Force
    $archive=Join-Path (Split-Path $PSScriptRoot -Parent) "$assembly-$($meta.Version).zip"
    $files=@('plugin.json','switch.ico','QuickSwitch.Native.dll',$meta.ExecuteFileName) | ForEach-Object { Join-Path $out $_ }
    Compress-Archive -LiteralPath $files -DestinationPath $archive -Force
    Get-Item -LiteralPath $archive | Select-Object FullName,Length
} finally {Pop-Location}
