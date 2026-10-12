#PowerShell -ExecutionPolicy Bypass
param(
  [string]$QT_ROOT = "F:\qt\6.7.3\msvc2019_64",
  [string]$VCPKG_ROOT = "F:\vcpkg",
  [string]$BUILD_TYPE = "RelWithDebInfo",
  # Thumbprint of the code signing certificate, empty skips signing
  [string]$SIGNCERT = $env:SIGNCERT
)
# install/web-eid.wxs needs VisualStudioVersion and VCTOOLSREDISTDIR, import the VS developer environment if missing
if (-not $env:VCTOOLSREDISTDIR) {
  $vcvars = 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
  cmd /c "`"$vcvars`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
  }
}
$env:Path = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64;C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;C:\WINDOWS\System32\WindowsPowerShell\v1.0\' + $env:Path


#$env:PATH="C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.42.34433\bin\HostARM64\x86";"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.42.34433\bin\HostARM64\arm64";"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\VC\VCPackages";"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\TestWindow";"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\TeamFoundation\Team Explorer";"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\bin\Roslyn";"C:\Program Files (x86)\Microsoft SDKs\Windows\v10.0A\bin\NETFX 4.8 Tools\";"C:\Program Files\Microsoft Visual Studio\2022\Community\Team Tools\DiagnosticsHub\Collector";"C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\\arm64";"C:\Program Files (x86)\Windows Kits\10\bin\\arm64";"C:\Program Files\Microsoft Visual Studio\2022\Community\\MSBuild\Current\Bin\arm64";C:\Windows\Microsoft.NET\Framework64\v4.0.30319;"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\";"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\";"C:\Program Files\Parallels\Parallels Tools\Applications";"C:\Program Files (x86)\Common Files\Oracle\Java\java8path";"C:\Program Files (x86)\Common Files\Oracle\Java\javapath";C:\WINDOWS\system32;C:\WINDOWS;C:\WINDOWS\System32\Wbem;C:\WINDOWS\System32\WindowsPowerShell\v1.0\;C:\WINDOWS\System32\OpenSSH\;"C:\Program Files\SafeNet\Authentication\SAC\x64";"C:\Program Files\SafeNet\Authentication\SAC\x32";"C:\Program Files\dotnet\";"C:\Program Files\Git\cmd";"C:\Program Files\Git\mingw64\bin";"C:\Program Files\Git\usr\bin";C:\Users\kurtulus\AppData\Local\Microsoft\WindowsApps;C:\Users\kurtulus\.dotnet\tools;"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin";"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja";"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\VC\Linux\bin\ConnectionManagerExe"

#Push-Location -Path "$PROJECT_ROOT\build"
#& $cmake -A x64 "-DCMAKE_TOOLCHAIN_FILE=$vcpkgroot\scripts\buildsystems\vcpkg.cmake" "-DQt5_DIR=$qtdir/lib/cmake/Qt5" ..
#& $cmake --build .
#Pop-Location

& cmake "-DCMAKE_PREFIX_PATH=${QT_ROOT}" "-DQt6_DIR=${QT_ROOT}" "-DCMAKE_TOOLCHAIN_FILE=${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}" "-DSIGNCERT=${SIGNCERT}" -A x64 -B buildwin -S .
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& cmake --build buildwin --config ${BUILD_TYPE}
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& cmake --build buildwin --config ${BUILD_TYPE} --target installer
exit $LASTEXITCODE
