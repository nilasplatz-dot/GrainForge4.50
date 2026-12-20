@echo off
setlocal
REM Requirements: Visual Studio 2022 (Desktop development with C++), CMake 3.22+, Git.
REM Run from the repository root, preferably in the x64 Native Tools Command Prompt.
REM Optional: extra CMake arguments are passed through, e.g.
REM     build_windows.bat -DJUCE_DIR=C:\path\to\JUCE

cmake -B build -G "Visual Studio 17 2022" -A x64 %*
if errorlevel 1 goto :err

cmake --build build --config Release --target GrainForge_VST3 --parallel
if errorlevel 1 goto :err

echo.
echo Build succeeded:
echo build\GrainForge_artefacts\Release\VST3\GrainForge.vst3
echo Copy the complete .vst3 folder to C:\Program Files\Common Files\VST3\
goto :eof

:err
echo Build failed. Review the CMake/compiler output above.
exit /b 1
