@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "REV="
for /f %%i in ('git rev-parse --verify HEAD') do set "REV=%%i"
if not defined REV (
    echo A committed Git checkout is required. See GETTINGSTARTED.md.
    goto :failed
)
xmake config --clean --plat=windows --arch=x64 --mode=release --skyrim_version=1.6.1170 --yes || goto :failed
findstr /L /C:"gardner-lab-%REV%" build\BuildInfo.h >nul || (
    echo The generated build ID does not match Git HEAD.
    goto :failed
)
xmake build -y -j 4 || goto :failed
build\windows\x64\release\TPTests.exe || goto :failed
xmake install -y -o distrib || goto :failed
pushd Code\skyrim_ui || goto :failed
call pnpm install --frozen-lockfile --ignore-scripts --node-linker=hoisted || goto :ui_failed
call pnpm deploy:production || goto :ui_failed
if not exist dist\UI\index.html goto :ui_failed
popd
echo Built distrib\bin and Code\skyrim_ui\dist\UI. See PLAYING.md for setup.
popd
exit /b 0

:ui_failed
popd
:failed
popd
exit /b 1
