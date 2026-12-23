@echo off
REM Gera o .pkg do PS4 Fan Control (de dois cliques neste arquivo).
REM Usa o WSL/Ubuntu para rodar o build.sh que fica nesta mesma pasta.
title PS4 Fan Control - build

REM Entra na pasta deste .bat (funciona em qualquer drive/PC)
cd /d "%~dp0"

REM Garante quebras de linha Unix no build.sh (caso tenha sido editado no Windows)
wsl sed -i "s/\r$//" build.sh

wsl bash ./build.sh
if errorlevel 1 (
    echo.
    echo ==========================================================
    echo   DEU ERRO. Copie as mensagens acima e mande para o Claude.
    echo ==========================================================
) else (
    echo.
    echo ==========================================================
    echo   OK! O .pkg esta na pasta app\
    echo ==========================================================
    explorer "%~dp0app"
)
pause
