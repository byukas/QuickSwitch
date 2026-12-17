param([switch]$Test,[string]$Output = 'QuickSwitch.exe')
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    windres -i QuickSwitch.rc -o QuickSwitch.res.o -O coff
    if ($LASTEXITCODE) {throw "windres failed"}
    $flags = @('-std=c++17','-Os','-Wall','-Wextra','-s','-static','-municode','-D_WIN32_WINNT=0x0A00','-fno-exceptions','-fno-rtti')
    $libs = @('-lole32','-loleaut32','-loleacc','-luuid','-luser32','-lshell32','-lshlwapi')
    g++ @flags -mwindows main.cpp QuickSwitch.res.o -o $Output @libs
    if ($LASTEXITCODE) {throw "Build failed"}
    Get-Item -LiteralPath $Output | Select-Object Name,Length
    if ($Test) {
        g++ @flags integration.cpp -o integration.exe @libs
        if ($LASTEXITCODE) {throw "Test build failed"}
        & .\integration.exe
        if ($LASTEXITCODE) {throw "Integration test failed"}
        g++ @flags browse-test.cpp -o browse-test.exe @libs
        if ($LASTEXITCODE) {throw "Folder test build failed"}
        & .\browse-test.exe
        if ($LASTEXITCODE) {throw "Folder test failed"}
    }
} finally {
    Pop-Location
}
