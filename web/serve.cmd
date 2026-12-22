@echo off
rem Serves the repository folder on http://localhost:8777 for the web pages (needs Python). Close this window to stop it.
cd /d "%~dp0.."
start "" http://localhost:8777/web/host/latency.html
python -m http.server 8777
