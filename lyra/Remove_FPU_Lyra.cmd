@echo off
rem Removes the start script. Lyra OUT of the board, by USB-C. /root/falcon_fpu_lyra stays for manual use.
setlocal
if "%ADB%"=="" set "ADB=adb"
choice /c YN /m "Is the Lyra out of the board and connected by USB-C? Remove S99lyra"
if errorlevel 2 exit /b 1
"%ADB%" wait-for-device
"%ADB%" shell "[ -x /etc/init.d/S99lyra ] && /etc/init.d/S99lyra stop; rm -f /etc/init.d/S99lyra; if [ -f /root/S99lyra68k.orig ]; then mv -f /root/S99lyra68k.orig /etc/init.d/S99lyra68k; chmod 755 /etc/init.d/S99lyra68k; fi; sync; ls /etc/init.d | grep S99"
echo Done.
pause
