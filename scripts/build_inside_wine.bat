@echo off
setlocal enabledelayedexpansion

echo === [1/5] Configuring Symbian S60v3 Environment ===
set EPOCROOT=\
set PATH=C:\Perl\bin;C:\GCCE\bin;C:\epoc32\tools;C:\epoc32\gcc\bin;C:\windows\system32;C:\windows

perl -v
arm-none-symbianelf-g++ --version

echo === [2/5] Locating bld.inf ===
cd /d C:\N-PSX
if exist "group\bld.inf" (
    cd /d C:\N-PSX\group
) else if exist "bld.inf" (
    cd /d C:\N-PSX
) else (
    echo ERROR: bld.inf tidak ditemukan di root maupun folder group\
    exit /b 1
)

echo === [3/5] Running bldmake bldfiles ===
call bldmake bldfiles
if errorlevel 1 (
    echo ERROR: bldmake bldfiles gagal!
    exit /b 1
)

echo === [4/5] Compiling GCCE UREL ===
call abld build gcce urel
if errorlevel 1 (
    echo ERROR: abld build gcce urel gagal!
    exit /b 1
)

echo === [5/5] Packaging SIS / SISX ===
cd /d C:\N-PSX
set PKG_FILE=
for /r %%F in (*.pkg) do (
    set PKG_FILE=%%F
    goto :found_pkg
)

:found_pkg
if "%PKG_FILE%"=="" (
    echo WARNING: File .pkg tidak ditemukan, melewati pembuatan SIS.
    exit /b 0
)

for %%F in ("%PKG_FILE%") do (
    set PKG_DIR=%%~dpF
    set PKG_NAME=%%~nxF
    set BASE_NAME=%%~nF
)

cd /d "%PKG_DIR%"
makesis "%PKG_NAME%" "%BASE_NAME%.sis"
if errorlevel 1 (
    echo ERROR: makesis gagal!
    exit /b 1
)

rem Buat sertifikat self-signed jika belum tersedia di repo untuk tanda tangan S60v3
if not exist "cert.cer" (
    makekeys -cert -len 2048 -dname "CN=StellarDragon O=N-PSX C=ID" key.pem cert.cer
)
signsis "%BASE_NAME%.sis" "%BASE_NAME%.sisx" cert.cer key.pem
if errorlevel 1 (
    echo ERROR: signsis gagal!
    exit /b 1
)

echo === BUILD SUCCESS: %BASE_NAME%.sisx ===
exit /b 0
