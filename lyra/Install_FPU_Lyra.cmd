@echo off
rem Installs falcon_fpu_lyra 1.3 (68882 FPU of the Falcon030) and its start script on a Luckfox Lyra.
rem ONLY with the Lyra OUT of the v7.F board, connected by USB-C. Needs adb in the PATH (or set ADB).
setlocal
if "%ADB%"=="" set "ADB=adb"
echo.
echo  *** WARNING: the Lyra must be OUT of the v7.F board            ***
echo  *** (its USB-C feeds 5 V back into the board through U1)       ***
echo.
choice /c YN /m "Is the Lyra out of the board and connected by USB-C"
if errorlevel 2 exit /b 1
"%ADB%" wait-for-device
"%ADB%" shell "for s in /etc/init.d/S99lyra /etc/init.d/S99lyra68k; do [ -x $s ] && $s stop; done; killall falcon_fpu_lyra lyra68k_emu 2>/dev/null; true"
"%ADB%" push "%~dp0falcon_fpu_lyra" /root/falcon_fpu_lyra.new || goto bad
"%ADB%" push "%~dp0S99lyra" /etc/init.d/S99lyra || goto bad
"%ADB%" push "%~dp0falcon_fpu.conf" /root/falcon_fpu.conf || goto bad
"%ADB%" shell "mv -f /root/falcon_fpu_lyra.new /root/falcon_fpu_lyra && chmod 755 /root/falcon_fpu_lyra /etc/init.d/S99lyra && if [ -f /etc/init.d/S99lyra68k ]; then mv -f /etc/init.d/S99lyra68k /root/S99lyra68k.orig; fi; sync; md5sum /root/falcon_fpu_lyra; /root/falcon_fpu_lyra --help | head -1"
echo.
echo Installed. The md5 above must be c43dd8d7d1bb32e91250172148b4dd21 and the version 1.3.
echo Unplug the USB-C, put the Lyra in U1 (U9 EMPTY) and power on the board with the Falcon core.
pause
exit /b 0
:bad
echo Copy failed.
pause
exit /b 1
