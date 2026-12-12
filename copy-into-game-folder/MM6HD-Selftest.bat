@echo off
rem Self-test: starts the game in test mode. It clicks its own way into the game world, takes screenshots
rem (subfolder shots) and quits after about one minute. Do not touch mouse and keyboard meanwhile.
rem Selbsttest: startet das Spiel im Testmodus. Es klickt sich selbst bis in die Spielwelt, macht
rem Bildschirmfotos (Unterordner shots) und beendet sich nach etwa einer Minute. Maus und Tastatur ruhen lassen.
cd /d "%~dp0"
copy /y mm6hd.ini mm6hd.ini.bak >nul
(echo [MM6HD]& echo Enabled=1& echo Widescreen=1& echo Scale=0& echo TargetMs=20& echo Test=1& echo InternalShots=1) > mm6hd.ini
copy /y selftest\mm6hd-test.txt mm6hd-test.txt >nul
start /wait "" MM6.exe
copy /y mm6hd.ini.bak mm6hd.ini >nul
del mm6hd.ini.bak mm6hd-test.txt
echo.
echo Self-test finished. The screenshots are in the folder shots. You can close this window.
echo Selbsttest beendet. Die Bildschirmfotos liegen im Ordner shots. Dieses Fenster kann geschlossen werden.
pause
