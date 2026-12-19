@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
set PY=C:\Users\egori\AppData\Local\Programs\Python\Python311\Scripts
"%PY%\cmake.exe" -S "%~dp0." -B "%~dp0build\%1" -G Ninja -DCMAKE_BUILD_TYPE=%1 -DCMAKE_MAKE_PROGRAM="%PY%\ninja.exe" >nul || exit /b 1
"%PY%\cmake.exe" --build "%~dp0build\%1" %2 %3 %4
