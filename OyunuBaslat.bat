@echo off
setlocal
chcp 65001 >nul
title League-Soccer

set "RUN_DIR=%~dp0build-win\Release"
set "EXE_PATH=%RUN_DIR%\gameplayfootball.exe"

if not exist "%EXE_PATH%" (
    echo [HATA] Oyun dosyasi bulunamadi:
    echo   "%EXE_PATH%"
    echo.
    echo Once projeyi derlemeniz gerekiyor.
    pause
    exit /b 1
)

pushd "%RUN_DIR%"
if errorlevel 1 (
    echo [HATA] Calisma klasorune gecilemedi: "%RUN_DIR%"
    pause
    exit /b 1
)

gameplayfootball.exe %*
set "EXIT_CODE=%ERRORLEVEL%"
popd

if not "%EXIT_CODE%"=="0" (
    echo.
    echo [UYARI] Oyun hata kodu ile kapandi: %EXIT_CODE%
    pause
)

exit /b %EXIT_CODE%
