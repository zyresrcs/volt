@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
set IM=F:\Projects\VanityLeft4Dead2\imgui
set LUA=F:\Projects\L4D2Lua\third_party\lua\src
rem Lua 5.4 is compiled as C++ (exceptions instead of longjmp), once
if not exist out\lua54.lib (
  if not exist out\lua mkdir out\lua
  for %%f in (%LUA%\*.c) do if /I not "%%~nxf"=="lua.c" if /I not "%%~nxf"=="luac.c" cl /nologo /O2 /MT /EHsc /TP /c /D_CRT_SECURE_NO_WARNINGS /W0 %%f /Fo:out\lua\ >nul || exit /b 1
  lib /nologo /out:out\lua54.lib out\lua\*.obj || exit /b 1
)
cl /nologo /O2 /MT /EHsc /W3 /std:c++17 /LD /I%IM% /I%IM%\backends /I%LUA% menu.cpp %IM%\imgui.cpp %IM%\imgui_draw.cpp %IM%\imgui_tables.cpp %IM%\imgui_widgets.cpp %IM%\backends\imgui_impl_win32.cpp %IM%\backends\imgui_impl_dx9.cpp out\lua54.lib /Fo:out\ /Fe:out\menu.dll /link /DLL user32.lib gdi32.lib dwmapi.lib || exit /b 1
echo BUILD OK
