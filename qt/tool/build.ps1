[CmdletBinding()]
param(
 [string]$QtPath=$env:RADAR_QT_PATH,
 [string]$Generator='Visual Studio 18 2026',
 [switch]$SkipChecks,
 [switch]$ZipOnly,
 [string]$MakeNSIS
)
$ErrorActionPreference='Stop'
$projectRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$oldLocation=Get-Location
$oldPath=$env:PATH
try {
 Set-Location $projectRoot
 if(-not $QtPath){$QtPath='F:/toolchains/Qt/6.8.3/msvc2022_64'}
 if(-not (Test-Path -LiteralPath (Join-Path $QtPath 'bin/windeployqt.exe'))){throw '请用 -QtPath 指定 Qt 6.8.3 MSVC x64 SDK 目录。'}
 $source=Get-Content CMakeLists.txt -Raw
 if($source -notmatch 'project\(Sub2APIRadarQt VERSION (\d+\.\d+\.\d+)'){throw '找不到 Qt 版本号。'}
 $version=$Matches[1]
 $model=Get-Content model.h -Raw
 if($model -notmatch ('version = "'+[regex]::Escape($version)+'"')){throw 'model.h 与 CMakeLists.txt 版本号不同。'}
 $env:PATH=(Join-Path $QtPath 'bin')+';'+$oldPath
 & cmake -S . -B build -G $Generator -A x64 "-DCMAKE_PREFIX_PATH=$QtPath"
 if($LASTEXITCODE -ne 0){throw 'CMake 配置失败。'}
 & cmake --build build --config Release --parallel
 if($LASTEXITCODE -ne 0){throw 'Release 编译失败。'}
 if(-not $SkipChecks){
  & ctest --test-dir build -C Release --output-on-failure
  if($LASTEXITCODE -ne 0){throw '领域测试失败。'}
 }
 $bundle=Join-Path $projectRoot 'build/bundle'
 New-Item -ItemType Directory -Force $bundle | Out-Null
 Copy-Item build/Release/sub2api_radar_qt.exe $bundle -Force
 & (Join-Path $QtPath 'bin/windeployqt.exe') --release --no-translations --no-opengl-sw --no-system-d3d-compiler (Join-Path $bundle 'sub2api_radar_qt.exe')
 if($LASTEXITCODE -ne 0){throw 'Qt 运行库部署失败。'}
 $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
 $visualStudio=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
 $redist=Get-ChildItem -Path (Join-Path $visualStudio 'VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT') -Directory | Sort-Object FullName -Descending | Select-Object -First 1
 if(-not $redist){throw '找不到 Visual C++ x64 运行库。'}
 Copy-Item -Path (Join-Path $redist.FullName '*.dll') -Destination $bundle -Force
 Copy-Item THIRD-PARTY-NOTICES.txt $bundle -Force
 Copy-Item licenses $bundle -Recurse -Force
 Copy-Item README.md (Join-Path $bundle 'README.txt') -Force
 Copy-Item docs $bundle -Recurse -Force
 if(-not $SkipChecks){
  # The smoke test can target the distributable, not a developer PATH.
  $env:RADAR_QT_EXE=Join-Path $bundle 'sub2api_radar_qt.exe'
  & node tool/smoke.cjs
  Remove-Item Env:RADAR_QT_EXE
  if($LASTEXITCODE -ne 0){throw 'Windows 窗口与本地登录检查失败。'}
  & node tool/dpi-smoke.cjs
  if($LASTEXITCODE -ne 0){throw 'Qt 缩放布局检查失败。'}
 }
 $output=Join-Path $projectRoot 'dist'
 New-Item -ItemType Directory -Force $output | Out-Null
 $zip=Join-Path $output "Sub2API-Radar-Qt-$version-windows-x64.zip"
 Compress-Archive -Path (Join-Path $bundle '*') -DestinationPath $zip -Force
 if(-not $ZipOnly){
  if(-not $MakeNSIS){
   $cmd=Get-Command makensis -ErrorAction SilentlyContinue
   if($cmd){$MakeNSIS=$cmd.Source}else{$MakeNSIS=Get-ChildItem -Path (Join-Path $env:LOCALAPPDATA 'electron-builder/Cache/nsis-*/**/makensis.exe') -File -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName}
  }
  if(-not $MakeNSIS){throw '未找到 NSIS，可通过 -MakeNSIS 指定，或 -ZipOnly 仅生成便携包。'}
  $installer=Join-Path $output "Sub2API-Radar-Qt-Setup-$version.exe"
  & $MakeNSIS /WX /INPUTCHARSET UTF8 /V2 "/DVERSION=$version" "/DBUNDLE=$bundle" "/DOUTPUT=$installer" (Join-Path $PSScriptRoot 'installer.nsi')
  if($LASTEXITCODE -ne 0){throw 'NSIS 编译失败。'}
 }
 Get-ChildItem $output -File | Where-Object {$_.Name -match [regex]::Escape($version) -and $_.Extension -in '.zip','.exe'} | ForEach-Object {
  $hash=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
  Set-Content -LiteralPath ($_.FullName+'.sha256') -Value "$hash  $($_.Name)" -Encoding ascii
  Write-Output $_.FullName
 }
 Write-Output '本地打包完成。未推送代码，未发布 Release 或热更新。'
}finally{$env:PATH=$oldPath;Set-Location $oldLocation}
