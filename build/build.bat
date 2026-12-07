@echo off
setlocal
:: ----------------------------------------------------------------
:: build.bat  -- recompile php_opcodedump.dll  (PHP 7.1.33 NTS x86)
::
:: Self-contained: builds against the PHP 7.1.33 NTS VC14 x86 development
:: pack bundled under this folder (build\php-7.1.33-devel-VC14-x86\).
:: That dev pack ships pre-generated headers and php7.lib, and already
:: carries PHP_COMPILER_ID="VC14", so the resulting module's build id
:: matches the VC14 runtime php7.dll with no config patching required.
::
:: Requirements:
::   Visual C++ build tools with x86 native tools (vcvars32.bat).
::   The toolset version does not matter: the module build id comes from
::   the dev pack's config.w32.h (VC14), not from the compiler in use.
:: ----------------------------------------------------------------
set SCRIPT_DIR=%~dp0
set SRC=%SCRIPT_DIR%..\src
set OUT=%SCRIPT_DIR%out
set DEVPACK=%SCRIPT_DIR%php-7.1.33-devel-VC14-x86
set INC=%DEVPACK%\include
set LIB=%DEVPACK%\lib

:: Locate vcvars32.bat (edit VCVARS if your install lives elsewhere).
set VCVARS=C:\BuildTools\VC\Auxiliary\Build\vcvars32.bat

if not exist "%INC%\main\php.h" (
    echo ERROR: dev pack headers not found at %INC%\main\php.h
    echo        Download php-devel-pack-7.1.33-nts-Win32-VC14-x86.zip from
    echo        https://windows.php.net/downloads/releases/archives/
    echo        and extract it so that %DEVPACK% exists.
    exit /b 1
)
if not exist "%LIB%\php7.lib" (
    echo ERROR: php7.lib not found at %LIB%\php7.lib
    exit /b 1
)
if not exist "%VCVARS%" (
    echo ERROR: vcvars32.bat not found at %VCVARS%
    echo        Edit the VCVARS variable in this script to point at your install.
    exit /b 1
)

if not exist "%OUT%" mkdir "%OUT%"

call "%VCVARS%" > nul 2>&1
if errorlevel 1 ( echo ERROR: vcvars32.bat failed. & exit /b 1 )

echo [1/2] Compiling opcodedump.c ...
cl.exe /nologo /c /MD /O2 /W3 /wd4996 ^
    /DWIN32 /D_WINDOWS /DZEND_WIN32=1 /DPHP_WIN32=1 ^
    /DCOMPILE_DL_OPCODEDUMP /DZEND_DEBUG=0 ^
    /D_USE_32BIT_TIME_T=1 ^
    /I"%INC%" /I"%INC%\main" /I"%INC%\Zend" ^
    /I"%INC%\TSRM" /I"%INC%\win32" /I"%INC%\ext" ^
    /Fo"%OUT%\opcodedump.obj" ^
    "%SRC%\opcodedump.c"
if errorlevel 1 ( echo ERROR: Compilation failed. & exit /b 1 )

echo [2/2] Linking php_opcodedump.dll ...
link.exe /nologo /DLL ^
    /OUT:"%OUT%\php_opcodedump.dll" ^
    /LIBPATH:"%LIB%" ^
    "%OUT%\opcodedump.obj" ^
    php7.lib
if errorlevel 1 ( echo ERROR: Linking failed. & exit /b 1 )

echo.
echo SUCCESS: %OUT%\php_opcodedump.dll
echo Copy it to  ..\runtime\ext\php_opcodedump.dll  to deploy.
endlocal
