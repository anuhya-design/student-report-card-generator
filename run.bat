@echo off
setlocal
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
cd /d "%~dp0"

if not exist "build\student_report_card.exe" (
  echo Building Student Report Card Generator...
  cmake -S . -B build -G "MinGW Makefiles"
  if errorlevel 1 exit /b 1
  cmake --build build
  if errorlevel 1 exit /b 1
)

start "" /b powershell.exe -NoProfile -WindowStyle Hidden -Command "$until=(Get-Date).AddSeconds(30); while ((Get-Date) -lt $until) { $client=$null; try { $client=New-Object Net.Sockets.TcpClient; $client.Connect('127.0.0.1',8080); $client.Close(); Start-Process -FilePath 'msedge' -ArgumentList '--app=http://localhost:8080'; exit } catch { if ($client) { $client.Close() }; Start-Sleep -Milliseconds 500 } }; exit 1"
build\student_report_card.exe
endlocal
