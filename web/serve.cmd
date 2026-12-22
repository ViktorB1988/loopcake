@echo off
rem Serves the repository folder on http://localhost:8777 for the web pages (needs Python). Close this window to stop it.
cd /d "%~dp0.."
start "" http://localhost:8777/web/app/index.html
python web\serve.py 8777
