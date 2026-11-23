@echo off
rem Install mm2fix into a Midtown Madness 2 folder. Adds files; changes none of the game's.
setlocal
set "HERE=%~dp0"
set "GAME=%~1"
if "%GAME%"=="" set /p "GAME=Folder that contains midtown2.exe: "
if not exist "%GAME%\midtown2.exe" (
  echo No midtown2.exe in "%GAME%".
  pause
  exit /b 1
)
set "WANT=4f24cf2d1ee4f883fc005f875ca0226653a74a8cbef00a871cd1acf7d5174eb0"
set "HAVE="
for /f "skip=1 tokens=* delims=" %%h in ('certutil -hashfile "%GAME%\midtown2.exe" SHA256') do if not defined HAVE set "HAVE=%%h"
set "HAVE=%HAVE: =%"
if /i not "%HAVE%"=="%WANT%" (
  echo midtown2.exe is not the supported build 3393 ^(RIP version^). Nothing installed.
  pause
  exit /b 1
)
rem every copy is checked: a folder that cannot be written to (under Program Files, say) must not end in "Installed."
copy /y "%HERE%mm2fix.dll" "%GAME%\" >nul || goto failed
copy /y "%HERE%mm2launch.exe" "%GAME%\" >nul || goto failed
copy /y "%HERE%mm2fix-masks.bin" "%GAME%\" >nul || goto failed
if not exist "%GAME%\mm2fix.ini" copy "%HERE%mm2fix.ini" "%GAME%\" >nul || goto failed
echo Installed. Start the game with mm2launch.exe in "%GAME%".
pause
exit /b 0
:failed
echo A file could not be copied to "%GAME%". Not installed completely.
echo If the game is under "Program Files", run this as administrator or move the game to another folder.
pause
exit /b 1
