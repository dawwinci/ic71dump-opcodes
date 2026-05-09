@echo off
setlocal
:: ----------------------------------------------------------------
:: build.bat  — recompile php_opcodedump.dll  (PHP 7.1.33 NTS x86)
::
:: Requirements:
::   Visual Studio Build Tools 2017 (VC15) with x86 native tools
::     (VC15 runtime is compatible with PHP 7.1 on Windows 10/11)
::   PHP 7.1.33 source tree at:
::     C:\Users\sabin\Desktop\php_v1_dump\php-7.1.33-src
::   (Headers and php7.lib are taken from there automatically)
:: ----------------------------------------------------------------
set SCRIPT_DIR=%~dp0
set SRC=%SCRIPT_DIR%..\src
set OUT=%SCRIPT_DIR%out
set PHP_SRC=C:\Users\sabin\Desktop\dump+opcodes\clean-php7133\src\php-7.1.33-src
set PHP_INC=%PHP_SRC%
set PHP_LIB=%PHP_SRC%\Release

if not exist "%PHP_SRC%\main\php.h" (
    echo ERROR: PHP 7.1.33 source not found at %PHP_SRC%\main\php.h
    echo        Check that php-7.1.33-src is in the expected location.
    exit /b 1
)

if not exist "%PHP_LIB%\php7.lib" (
    echo ERROR: php7.lib not found at %PHP_LIB%\php7.lib
    exit /b 1
)

if not exist "%OUT%" mkdir "%OUT%"

call "C:\BuildTools\VC\Auxiliary\Build\vcvars32.bat" > nul 2>&1
if errorlevel 1 (
    echo ERROR: vcvars32.bat not found. Install Visual Studio Build Tools 2017.
    exit /b 1
)

echo [1/2] Compiling opcodedump.c ...
cl.exe /nologo /c /MD /O2 /W3 /wd4996 ^
    /DWIN32 /D_WINDOWS /DZEND_WIN32=1 /DPHP_WIN32=1 ^
    /DCOMPILE_DL_OPCODEDUMP /DZEND_DEBUG=0 ^
    /D_USE_32BIT_TIME_T=1 ^
    /I"%PHP_INC%" /I"%PHP_INC%\main" /I"%PHP_INC%\Zend" ^
    /I"%PHP_INC%\TSRM" /I"%PHP_INC%\win32" /I"%PHP_INC%\ext" ^
    /Fo"%OUT%\opcodedump.obj" ^
    "%SRC%\opcodedump.c"
if errorlevel 1 ( echo ERROR: Compilation failed. & exit /b 1 )

echo [2/2] Linking php_opcodedump.dll ...
link.exe /nologo /DLL ^
    /OUT:"%OUT%\php_opcodedump.dll" ^
    /LIBPATH:"%PHP_LIB%" ^
    "%OUT%\opcodedump.obj" ^
    php7.lib
if errorlevel 1 ( echo ERROR: Linking failed. & exit /b 1 )

echo.
echo SUCCESS: %OUT%\php_opcodedump.dll
echo Copy it to  ..\runtime\ext\php_opcodedump.dll  to deploy.
endlocal
