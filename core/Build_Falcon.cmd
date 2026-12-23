@echo off
rem Builds the Falcon030 core from the command line with Quartus Prime 17.0 (about 40 minutes).
rem Set QUARTUS_BIN if Quartus is somewhere else.
setlocal
if "%QUARTUS_BIN%"=="" set "QUARTUS_BIN=C:\intelFPGA\17.0\quartus\bin64"
cd /d "%~dp0qm10cl120" || exit /b 1
if not exist "%QUARTUS_BIN%\quartus_sh.exe" (echo Quartus not found in %QUARTUS_BIN% & pause & exit /b 1)
"%QUARTUS_BIN%\quartus_sh" --flow compile falcon_qm10cl120
if errorlevel 1 (echo BUILD FAILED & pause & exit /b 1)
echo.
findstr /c:"Worst-case setup slack" /c:"Worst-case hold slack" output_files\falcon_qm10cl120.sta.rpt
findstr /c:"Timing requirements not met" output_files\falcon_qm10cl120.sta.rpt >nul && echo TIMING NOT MET: do not use this .rbf, try another SEED in the .qsf && pause && exit /b 1
echo Done: qm10cl120\output_files\falcon_qm10cl120.rbf
pause
