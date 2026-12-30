@echo off
title Knockout City PS5
where py >nul 2>nul
if errorlevel 1 (python "%~dp0koc_ps5.py" %*) else (py -3 "%~dp0koc_ps5.py" %*)
if errorlevel 1 pause
