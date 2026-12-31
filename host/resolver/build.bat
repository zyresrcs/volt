@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
cl /nologo /O2 /MT /EHsc /W3 /std:c++17 test_resolver.cpp /Fo:out\ /Fe:out\test_resolver.exe || exit /b 1
echo BUILD OK
