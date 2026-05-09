@echo off
setlocal
set PHP_SRC=C:\Users\sabin\Desktop\php_v1_dump\php-7.1.33-src
set PHP_INC=%PHP_SRC%
set PHP_LIB=%PHP_SRC%\Release
set JSON_SRC=%PHP_SRC%\ext\json
set OUT=%~dp0out

if not exist "%OUT%" mkdir "%OUT%"

call "C:\BuildTools\VC\Auxiliary\Build\vcvars32.bat" > nul 2>&1

echo [1/2] Compiling php_json sources ...
cl.exe /nologo /c /MD /O2 /W3 /wd4996 ^
    /DWIN32 /D_WINDOWS /DZEND_WIN32=1 /DPHP_WIN32=1 ^
    /DCOMPILE_DL_JSON /DZEND_DEBUG=0 ^
    /DZEND_ENABLE_STATIC_TSRMLS_CACHE=1 ^
    /D_USE_32BIT_TIME_T=1 ^
    /I"%PHP_INC%" /I"%PHP_INC%\main" /I"%PHP_INC%\Zend" ^
    /I"%PHP_INC%\TSRM" /I"%PHP_INC%\win32" /I"%PHP_INC%\ext" ^
    /Fo"%OUT%\\" ^
    "%JSON_SRC%\json.c" ^
    "%JSON_SRC%\json_encoder.c" ^
    "%JSON_SRC%\json_parser.tab.c" ^
    "%JSON_SRC%\json_scanner.c"
if errorlevel 1 ( echo ERROR: Compilation failed. & exit /b 1 )

echo [2/2] Linking php_json.dll ...
link.exe /nologo /DLL ^
    /OUT:"%OUT%\php_json.dll" ^
    /LIBPATH:"%PHP_LIB%" ^
    "%OUT%\json.obj" ^
    "%OUT%\json_encoder.obj" ^
    "%OUT%\json_parser.tab.obj" ^
    "%OUT%\json_scanner.obj" ^
    php7.lib
if errorlevel 1 ( echo ERROR: Linking failed. & exit /b 1 )

echo.
echo SUCCESS: %OUT%\php_json.dll
endlocal
