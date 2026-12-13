@echo off
setlocal EnableDelayedExpansion
:: Xiaomi Pad 5 Pro (elish) HyperOS 4 (OS4.0.6.0) + Linux 6.18.32 Fastboot Flash Script (Clean All)

set "BASE_DIR=%~dp0"
set "IMG_DIR=%BASE_DIR%images"
set "ALL_ARGS=%*"
set "FB_ONLY_ARGS="

:parse_fb_args
if "%~1"=="" goto fb_args_done
if /I "%~1"=="--panel" (
    shift
    shift
    goto parse_fb_args
)
set "PANEL_ARG=%~1"
if /I "!PANEL_ARG:~0,8!"=="--panel=" (
    shift
    goto parse_fb_args
)
if /I "%~1"=="--no-magisk" (
    shift
    goto parse_fb_args
)
set "FB_ONLY_ARGS=!FB_ONLY_ARGS! %1"
shift
goto parse_fb_args
:fb_args_done

set "ELISH_SKIP_REBOOT=1"
call "%BASE_DIR%flash_all_except_storage.bat" %ALL_ARGS%
if errorlevel 1 exit /B 1

if exist "%IMG_DIR%\userdata.img" (
    fastboot %FB_ONLY_ARGS% flash userdata "%IMG_DIR%\userdata.img" || (echo "Flash userdata error" & exit /B 1)
) else (
    fastboot %FB_ONLY_ARGS% erase userdata || (echo "Erase userdata error" & exit /B 1)
)

if exist "%IMG_DIR%\metadata.img" (
    fastboot %FB_ONLY_ARGS% flash metadata "%IMG_DIR%\metadata.img" || (echo "Flash metadata error" & exit /B 1)
) else (
    fastboot %FB_ONLY_ARGS% erase metadata || (echo "Erase metadata error" & exit /B 1)
)

fastboot %FB_ONLY_ARGS% set_active a || fastboot %FB_ONLY_ARGS% --set-active=a || (echo "Set active slot a error" & exit /B 1)
fastboot %FB_ONLY_ARGS% continue || fastboot %FB_ONLY_ARGS% reboot || (echo "Reboot error" & exit /B 1)
exit /B 0
