# The driver's core on this PC with MSVC (the Build Tools) and ESP-IDF's CMake and Ninja: the full build and its test,
# then each opt-out built and tested. Run from anywhere:
#     powershell -File components\mini12864\test\host\run_host_tests.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$vcvars = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products * -latest -property installationPath
$vcvars = Join-Path $vcvars 'VC\Auxiliary\Build\vcvars64.bat'
$tools = if ($env:OM_IDF_ROOT) { Join-Path $env:OM_IDF_ROOT 'tools\tools' } else { 'C:\workspace\esp\tools\tools' }
$cmake = (Get-ChildItem (Join-Path $tools 'cmake') -Recurse -Filter cmake.exe | Select-Object -First 1).FullName
$ninja = (Get-ChildItem (Join-Path $tools 'ninja') -Recurse -Filter ninja.exe | Select-Object -First 1).FullName
$builds = @(
    @{ name = 'all'; options = '' },
    @{ name = 'single_buffer'; options = '-DMINI12864_DOUBLE_BUFFER=OFF' },
    @{ name = 'no_calibrate'; options = '-DMINI12864_CALIBRATE=OFF' },
    @{ name = 'one_bit'; options = '-DMINI12864_GREY=OFF -DMINI12864_CALIBRATE=OFF' }
)
$failed = @()
foreach ($build in $builds) {
    $dir = Join-Path $env:TEMP "mini12864_host_$($build.name)"
    $line = "`"$vcvars`" >nul && `"$cmake`" -G Ninja -DCMAKE_MAKE_PROGRAM=`"$ninja`" -DCMAKE_BUILD_TYPE=Release $($build.options) -S `"$here`" -B `"$dir`" >nul && `"$cmake`" --build `"$dir`" && `"$dir\test.exe`""
    cmd /c $line
    if ($LASTEXITCODE -ne 0) { $failed += $build.name }
    Write-Output "$($build.name): exit $LASTEXITCODE"
}
if ($failed.Count -gt 0) { Write-Output "VERDICT FAIL $($failed -join ', ')"; exit 1 }
Write-Output 'VERDICT PASS'
