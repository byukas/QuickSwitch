param([Parameter(Mandatory)][string]$FlowDir)
$ErrorActionPreference='Stop'
$root=Join-Path $PSScriptRoot ('test-' + [guid]::NewGuid().ToString('N'))
$manifest=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'plugin.json') -Raw | ConvertFrom-Json
$archive=Join-Path (Split-Path $PSScriptRoot -Parent) "Flow.Launcher.Plugin.QuickSwitch-$($manifest.Version).zip"
Expand-Archive -LiteralPath $archive -DestinationPath $root
$manifest=Get-Content -LiteralPath (Join-Path $root 'plugin.json') -Raw | ConvertFrom-Json
$files=Get-ChildItem -LiteralPath $root
if ($files.Count -ne 4 -or ($files.Name -notcontains $manifest.IcoPath) -or ($files.Name -notcontains 'QuickSwitch.Native.dll')) { throw 'Bad archive layout' }
[void][Reflection.Assembly]::LoadFrom((Join-Path $FlowDir 'Flow.Launcher.Plugin.dll'))
$core=[Reflection.Assembly]::LoadFrom((Join-Path $FlowDir 'Flow.Launcher.Core.dll'))
$loaderType=$core.GetType('Flow.Launcher.Core.Plugin.PluginAssemblyLoader',$true)
$flags=[Reflection.BindingFlags]'Public,NonPublic,Instance,DeclaredOnly'
$loader=$loaderType.GetConstructors($flags)[0].Invoke([object[]]@([string][IO.Path]::Combine($root,$manifest.ExecuteFileName)))
$assembly=$loaderType.GetMethod('LoadAssemblyAndDependencies',$flags).Invoke($loader,$null)
$type=$loaderType.GetMethod('FromAssemblyGetTypeOfInterface',$flags).Invoke($loader,[object[]]@($assembly,[Flow.Launcher.Plugin.IAsyncPlugin]))
Write-Host "Flow loader: $($type.FullName)"
$meta=[Flow.Launcher.Plugin.PluginMetadata]::new()
$meta.ExecuteFileName=$manifest.ExecuteFileName
$meta.IcoPath=$manifest.IcoPath
$meta.Name=$manifest.Name
$meta.ID=$manifest.ID
$meta.ActionKeyword=$manifest.ActionKeyword
$meta.GetType().GetProperty('PluginDirectory').SetValue($meta,$root)
$meta.GetType().GetProperty('PluginSettingsDirectoryPath').SetValue($meta,(Join-Path $root 'settings'))
$ctx=[Flow.Launcher.Plugin.PluginInitContext]::new($meta,$null)
function Read-Menu([string]$word) {
    $query=[Flow.Launcher.Plugin.Query]::new()
    $query.ActionKeyword='qs'
    $query.GetType().GetProperty('Search').SetValue($query,$word)
    $query.SearchTerms=@($word)
    $instance.QueryAsync($query,[Threading.CancellationToken]::None).GetAwaiter().GetResult()
}
function Assert-Menu([string]$word,[string]$match) {
    for ($i=0; $i -lt 50; $i++) {
        $rows=@(Read-Menu $word)
        if ($rows.Count -and $rows[0].Title -match $match) {Write-Host "OK qs $word $($rows[0].Title)";return}
        Start-Sleep -Milliseconds 80
    }
    throw "qs $word $($rows.Title) $($rows.SubTitle)"
}
function Start-TestPlugin {
    $script:instance=[Activator]::CreateInstance($type)
    $instance.InitAsync($ctx).GetAwaiter().GetResult() | Out-Null
}
$mutex=[Threading.Mutex]::new($false,'Local\QuickSwitch-TC-92eb4036')
try {
    Start-TestPlugin
    [void](@(Read-Menu 'lang ru')[0].Action.Invoke($null))
    Assert-Menu '' 'отдельно'
    $mutex.Dispose()
    Assert-Menu '' 'Перейти'
    Assert-Menu 'log' 'Автопереход'
    [void](@(Read-Menu 'manual')[0].Action.Invoke($null))
    Assert-Menu 'log' 'Ручной режим'
    $meta.Disabled=$true
    Start-Sleep -Milliseconds 150
    if (@(Read-Menu '').Count) { throw 'Disabled plugin returned results' }
    $free=$false
    $probe=[Threading.Mutex]::new($false,'Local\QuickSwitch-TC-92eb4036',[ref]$free)
    $probe.Dispose()
    if (!$free) {throw 'Disabled plugin is still holding mutex'}
    $meta.Disabled=$false
    Assert-Menu '' 'Перейти'
    $instance.Dispose()
    Start-TestPlugin
    Assert-Menu '' 'Перейти'
    Assert-Menu 'log' 'Ручной режим'
    [void](@(Read-Menu 'auto')[0].Action.Invoke($null))
    Assert-Menu 'log' 'Автопереход'
    if (@(Read-Menu 'jump').Count -ne 1) { throw 'Jump missing' }
    [void](@(Read-Menu 'lang en')[0].Action.Invoke($null))
    Assert-Menu '' 'Jump to the folder'
    Assert-Menu 'log' 'Automatic switching'
    Assert-Menu 'manual' 'Use Ctrl\+G only'
    $instance.Dispose()
    Start-TestPlugin
    Assert-Menu '' 'Jump to the folder'
    if (@(Read-Menu 'lang').Count -ne 3) {throw 'Missing language options'}
    $instance.Dispose()
    $created=$false
    $released=[Threading.Mutex]::new($false,'Local\QuickSwitch-TC-92eb4036',[ref]$created)
    $released.Dispose()
    if (!$created) {throw 'Mutex was not released'}
    Write-Host "PASS $root"
} finally {
    $mutex.Dispose()
    if ($instance) {$instance.Dispose()}
}

