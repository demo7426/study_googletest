@echo off
rem ============================================================================
rem  Generate an HTML gcov coverage report.
rem
rem  Usage:  coverage.bat            build + run tests + write report + open it
rem          coverage.bat nobrowser  same, but do not open the browser
rem
rem  Requires: MinGW g++ (ships gcov), CMake, Python + gcovr (pip install gcovr)
rem  Output:   build_cov\coverage\index.html
rem ============================================================================
setlocal

rem Some shells disable the per-user site directory; gcovr from "pip --user"
rem lives there, so make sure it is importable.
set "PYTHONNOUSERSITE="

set "ROOT=%~dp0"
set "BUILD=%ROOT%build_cov"
set "REPORT=%BUILD%\coverage\index.html"

if not exist "%BUILD%" mkdir "%BUILD%"
pushd "%BUILD%" || goto :error

echo [coverage] configure ...
cmake -G "MinGW Makefiles" -DENABLE_COVERAGE=ON .. || goto :error

echo [coverage] build ...
mingw32-make || goto :error

echo [coverage] run tests ...
googletest_test.exe
if errorlevel 1 echo [coverage] WARNING: some tests failed, report is still generated

rem Look for gcovr on PATH first, then in the default pip --user location.
set "GCOVR="
for %%I in (gcovr.exe) do if not "%%~$PATH:I"=="" set "GCOVR=%%~$PATH:I"
if not defined GCOVR if exist "%APPDATA%\Python\Python38\Scripts\gcovr.exe" set "GCOVR=%APPDATA%\Python\Python38\Scripts\gcovr.exe"
if not defined GCOVR (
  echo [coverage] gcovr not found. install it with:  pip install gcovr
  goto :error
)

echo [coverage] generate html ...
if not exist "%BUILD%\coverage" mkdir "%BUILD%\coverage"
"%GCOVR%" -r "%ROOT%." --filter ".*/src/.*" --html-details --html-title "tcp_socket coverage" -o "%REPORT%" || goto :error

echo.
echo [coverage] done: %REPORT%
if /i not "%~1"=="nobrowser" start "" "%REPORT%"

popd
endlocal
exit /b 0

:error
echo [coverage] FAILED.
popd
endlocal
exit /b 1
