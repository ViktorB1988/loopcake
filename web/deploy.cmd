@echo off
rem Uploads the web app to the server with scp (needs the SSH key). Usage: web\deploy.cmd [user@host]
setlocal
cd /d "%~dp0"
set "SERVER=%~1"
if "%SERVER%"=="" set "SERVER=viktor@stackframeapps.com"
set "DEST=/var/www/site/loopcake"

if not exist host\engine.wasm (
  echo host\engine.wasm is missing - build it first with web\build.sh
  exit /b 1
)

scp model.mjs snapshot.mjs "%SERVER%:%DEST%/" || goto :failed
scp app/index.html app/*.mjs "%SERVER%:%DEST%/app/" || goto :failed
scp host/engine-client.mjs host/worklet.js host/engine.wasm "%SERVER%:%DEST%/host/" || goto :failed
rem legal\ holds personal details, so it is not in Git. It is uploaded once the [[...]] placeholders are filled in.
if not exist legal\impressum.html goto :nolegal
findstr /l "[[" legal\*.html >nul && goto :nolegal
scp -r legal "%SERVER%:%DEST%/" || goto :failed
echo Uploaded to %SERVER%
exit /b 0

:nolegal
echo Uploaded to %SERVER%, but NOT the legal pages: create or fill in web\legal\ first.
exit /b 0

:failed
echo Upload failed.
exit /b 1
