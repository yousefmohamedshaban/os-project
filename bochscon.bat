@echo off
set "PROJECT_DIR=%~dp0"
set "FOS_ROOT=%PROJECT_DIR%..\..\.."
set "PATH=%FOS_ROOT%\bin;%FOS_ROOT%\opt\cross\bin;%PATH%"

start "" cmd.exe /k bochs.exe -q