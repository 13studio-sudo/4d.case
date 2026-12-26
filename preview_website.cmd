@echo off
rem 4D CASE HYBRID X - shows the website of this folder in the browser, before it is online. Double-click. Nothing is installed, and only this computer can see it.
rem YouTube films and the live 3D models do not run in a page that is opened as a file. Here they do.
title 4D CASE HYBRID X - website preview
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build\preview_website.ps1"
if errorlevel 1 pause
