@echo off
pushd "%~dp0"
"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /codepage:65001 /optimize+ /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.Web.Extensions.dll /out:..\Snimki.exe Analysis.cs Viewer.cs
set "buildCode=%ERRORLEVEL%"
popd
exit /b %buildCode%
