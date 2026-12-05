@echo off
rem Build ReplayLook.asi with MSVC (run from an "x64 Native Tools Command Prompt for VS")
where cl >nul 2>nul || (echo [x] cl.exe not found - open the x64 Native Tools prompt & exit /b 1)
cl /nologo /O2 /EHsc /MT /LD ReplayLook.cpp /link /OUT:ReplayLook.asi
if errorlevel 1 exit /b 1
echo.
echo [ok] ReplayLook.asi built