@echo off
cd /d "%~dp0"
if not exist build mkdir build
"%WinDir%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /codepage:65001 /target:winexe /out:build\NovaPS3.exe launcher\Disc.cs launcher\Nova.cs
