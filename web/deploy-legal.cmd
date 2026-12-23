@echo off
rem Uploads the Impressum and privacy pages (kept out of Git). The app itself is published by pushing to QA or LIVE.
setlocal
cd /d "%~dp0"
if not exist legal\impressum.html goto :missing
findstr /l "[[" legal\*.html >nul && goto :missing
scp legal/*.html viktor@stackframeapps.com:/var/www/loopcake/legal/ || exit /b 1
echo Uploaded.
exit /b 0

:missing
echo Create or fill in web\legal\ first.
exit /b 1
