@echo off
setlocal
:: Xiaomi Pad 5 Pro (elish) Fastboot Flash Script: Keep User Storage (No-Root / Magisk Disabled)
set "ELISH_NO_MAGISK=1"
call "%~dp0flash_all_except_storage.bat" %*
exit /B %ERRORLEVEL%
