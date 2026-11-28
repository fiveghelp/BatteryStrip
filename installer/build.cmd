@echo off
setlocal
pushd "%~dp0..\build" || exit /b 1
if not exist BatteryStrip.exe (
  echo Build BatteryStrip.exe with the root build.cmd first.
  popd
  exit /b 1
)
powershell.exe -NoProfile -Command "$sha=[Security.Cryptography.SHA256]::Create();$hash=[BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes('BatteryStrip.exe'))).Replace('-','');[IO.File]::WriteAllText('setup-payload.sha256',$hash)" || exit /b 1
"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /codepage:65001 /target:winexe /platform:x64 /optimize+ ^
 /reference:System.Windows.Forms.dll /reference:Microsoft.CSharp.dll /win32manifest:"..\installer\setup.manifest" ^
 /resource:BatteryStrip.exe,BatteryStrip.exe /resource:setup-payload.sha256,BatteryStrip.sha256 ^
 /out:BatteryStrip-Setup.exe "..\installer\Setup.cs"
set "result=%errorlevel%"
popd
exit /b %result%
