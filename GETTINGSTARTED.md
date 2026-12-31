# Build Gardner CD v2.10.0 on Windows

Use a short local checkout path without spaces, such as `C:\src\gardner`. Some native dependency tools have trouble with spaces. Use **Code → HTTPS** on the repository page, then run `git clone` with that address. Open a **Developer PowerShell for VS 2022** in the clone.

## Tools

- Git for Windows, Visual Studio 2022 with Desktop development with C++, the MSVC v143 x64 toolset and Windows SDK. The reference toolchain uses MSVC 14.44 and SDK 10.0.26100.0.
- xmake 3.1.0, CMake and Ninja. The first configure can download and compile native packages, including CEF.
- Node.js 20 and pnpm 9.15.9 for the Angular overlay. Run pnpm in `Code/skyrim_ui`.

All four library trees ship in the repository. A source ZIP lacks the Git history needed for the network version. Use a clone and check out the same revision on all machines.

## Compile, test and stage

For the 1.6.1170 Windows build, run `.\Build.bat` from the repository root. It stops on a failed step. It writes to the checkout and does not launch Skyrim or a server. To run the stages individually, use the following commands, stopping at any error.

```powershell
git rev-parse HEAD
xmake config --clean --plat=windows --arch=x64 --mode=release --skyrim_version=1.6.1170 --yes
Get-Content .\build\BuildInfo.h
xmake build -y -j 4
.\build\windows\x64\release\TPTests.exe
xmake install -y -o distrib
```

Check that `BUILD_COMMIT` in the generated header is `gardner-lab-` followed by all 40 characters from `git rev-parse HEAD`. Reconfigure after switching commits. The network version is tied to Git, so commit source changes before making matching client and server builds. Use a fresh checkout for another runtime or if outputs from different builds have mixed.

```powershell
Push-Location .\Code\skyrim_ui
pnpm install --frozen-lockfile --ignore-scripts --node-linker=hoisted
pnpm deploy:production
Pop-Location
```

Look for `SkyrimTogether.exe`, `EarlyLoad.dll`, `TPProcess.exe`, `libcef.dll`, `SkyrimTogetherServer.exe` and `STServer.dll` in `distrib\bin`. The overlay is a separate output at `Code\skyrim_ui\dist\UI\index.html`. Neither step installs the mod into a game directory. Follow [the local setup guide](PLAYING.md) for the next step.

## Faster checks and other targets

- For the native unit suite alone, configure as above, then run `xmake build -y TPTests` and `xmake run TPTests`.
- To rerun the mission packet tests after building, run `.\build\windows\x64\release\TPTests.exe "[gardner.mission.wire]"`. For an in-game check, use the [two-player test](PLAYING.md#check-mission-sync-with-two-players).
- To use less memory, lower the job count to `-j 2`.
- The xmake default `--skyrim_version=latest` targets 1.7.104. The 1.7.104 launcher requires a separately provisioned player kit. Use the explicit 1.6.1170 command for the local host instructions.
- A passing unit suite checks the code it exercises. Verify actual gameplay, session joins and save isolation separately before using valued characters.
