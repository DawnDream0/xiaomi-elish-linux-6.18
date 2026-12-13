@echo off
setlocal EnableDelayedExpansion
:: Xiaomi Pad 5 Pro (elish) HyperOS 4 (OS4.0.6.0) + Linux 6.18.32 Fastboot Flash Script (Keep User Storage)
:: Compatible with MiFlash (flash_all_except_storage.bat -s <serial>) and CLI:
::   flash_all_except_storage.bat -s <serial> [--panel csot|boe] [--no-magisk]

set "BASE_DIR=%~dp0"
set "IMG_DIR=%BASE_DIR%images"
set "PANEL_TYPE=%ELISH_PANEL%"
set "NO_MAGISK=%ELISH_NO_MAGISK%"
if "%NO_MAGISK%"=="" set "NO_MAGISK=0"
set "FB_ARGS="

:parse_args
if "%~1"=="" goto args_done
if /I "%~1"=="--panel" (
    set "PANEL_TYPE=%~2"
    shift
    shift
    goto parse_args
)
set "PANEL_ARG=%~1"
if /I "!PANEL_ARG:~0,8!"=="--panel=" (
    set "PANEL_TYPE=!PANEL_ARG:~8!"
    shift
    goto parse_args
)
if /I "%~1"=="--no-magisk" (
    set "NO_MAGISK=1"
    shift
    goto parse_args
)
set "FB_ARGS=!FB_ARGS! %1"
shift
goto parse_args
:args_done

:: 1. Verify target device is elish
fastboot %FB_ARGS% getvar product 2>&1 | findstr /r /c:"^product: *elish$" || (echo Mismatching image and device & exit /B 1)

:: 2. Resolve Linux 6.18.32 boot images (boot.img = Magisk v31.1, boot_noroot.img = no-root)
if "%NO_MAGISK%"=="1" (
    set "BOOT_IMG=%IMG_DIR%\boot_noroot.img"
) else (
    set "BOOT_IMG=%IMG_DIR%\boot.img"
)
set "DTBO_IMG=%IMG_DIR%\dtbo.img"
if not "!PANEL_TYPE!"=="" (
    if /I not "!PANEL_TYPE!"=="csot" if /I not "!PANEL_TYPE!"=="boe" (
        echo Unsupported panel !PANEL_TYPE! ^(expected csot or boe^)
        exit /B 1
    )
    set "VBOOT_IMG=%IMG_DIR%\vendor_boot_!PANEL_TYPE!.img"
) else (
    if exist "%IMG_DIR%\vendor_boot.img" (
        set "VBOOT_IMG=%IMG_DIR%\vendor_boot.img"
    ) else (
        set "VBOOT_IMG=%IMG_DIR%\vendor_boot_csot.img"
    )
)

for %%F in ("%IMG_DIR%\vbmeta.img" "%IMG_DIR%\vbmeta_system.img" "!BOOT_IMG!" "!VBOOT_IMG!" "!DTBO_IMG!" "%IMG_DIR%\super.img") do (
    if not exist "%%~F" (
        echo Missing required image: %%~F
        exit /B 1
    )
)

:: 3. Flash vbmeta_a/b and vbmeta_system_a/b (flags=0x00000003)
fastboot %FB_ARGS% flash vbmeta_a "%IMG_DIR%\vbmeta.img" || (echo "Flash vbmeta_a error" & exit /B 1)
fastboot %FB_ARGS% flash vbmeta_b "%IMG_DIR%\vbmeta.img" || (echo "Flash vbmeta_b error" & exit /B 1)
fastboot %FB_ARGS% flash vbmeta_system_a "%IMG_DIR%\vbmeta_system.img" || (echo "Flash vbmeta_system_a error" & exit /B 1)
fastboot %FB_ARGS% flash vbmeta_system_b "%IMG_DIR%\vbmeta_system.img" || (echo "Flash vbmeta_system_b error" & exit /B 1)

:: 4. Flash Linux 6.18.32 kernel chain to slot A
fastboot %FB_ARGS% flash dtbo_a "!DTBO_IMG!" || (echo "Flash dtbo_a error" & exit /B 1)
fastboot %FB_ARGS% flash vendor_boot_a "!VBOOT_IMG!" || (echo "Flash vendor_boot_a error" & exit /B 1)
fastboot %FB_ARGS% flash boot_a "!BOOT_IMG!" || (echo "Flash boot_a error" & exit /B 1)

:: 5. Flash super dynamic partitions
fastboot %FB_ARGS% flash super "%IMG_DIR%\super.img" || (echo "Flash super error" & exit /B 1)

:: 6. Set active slot A and reboot
fastboot %FB_ARGS% set_active a || fastboot %FB_ARGS% --set-active=a || (echo "Set active slot a error" & exit /B 1)
if not "%ELISH_SKIP_REBOOT%"=="1" (
    fastboot %FB_ARGS% continue || fastboot %FB_ARGS% reboot || (echo "Reboot error" & exit /B 1)
)
exit /B 0
