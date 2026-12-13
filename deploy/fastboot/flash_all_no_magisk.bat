@echo off
setlocal
:: Xiaomi Pad 5 Pro (elish) Fastboot Flash Script: Clean All (No-Root / Magisk Disabled)
set "ELISH_NO_MAGISK=1"
call "%~dp0flash_all.bat" %*
exit /B %ERRORLEVEL%
