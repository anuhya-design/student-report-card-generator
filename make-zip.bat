@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "$root=(Resolve-Path '%~dp0').Path; $destination=Join-Path $root 'student-report-card-generator.zip'; $items=Get-ChildItem -LiteralPath $root -Force | Where-Object { $_.Name -ne 'build' -and $_.FullName -ne $destination }; Compress-Archive -LiteralPath $items.FullName -DestinationPath $destination -Force"
if errorlevel 1 exit /b 1
echo Created student-report-card-generator.zip (build folder excluded).
endlocal
