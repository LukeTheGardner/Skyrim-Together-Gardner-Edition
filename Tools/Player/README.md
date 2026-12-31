# Windows launcher source for CD v2.10.0

This release contains source code. These instructions are for developers making a local test kit. The script has no publishing step. The launcher uses .NET Framework 4.8 and runs under the current Windows account. It selects the Steam client for 1.6.1170 or 1.7.104 and installs a separate game copy, save profile and matching server in a new `CD-2.10.0` directory. It leaves older installations and saves in place.

Only **Host** opens the server. It listens on all IPv4 interfaces on UDP 10578. Use a trusted private network. The launcher accepts only private IPv4 addresses and the new `CD2100` invite format. Everyone needs the same Git build, even when the edition label matches. The host has no time limit. Closing Skyrim stops the server. If the launcher exits unexpectedly, Windows removes the session’s `gardner.owner` file and the server shuts down. A manually started server needs an explicit stop.

Use Python 3.11 or later and the [native and UI toolchain](../../GETTINGSTARTED.md). Review the committed files at the chosen revision. Prepare a folder outside the repository containing the third-party notices for the packages used. Keep proprietary game files, personal data, tokens and previously played installations out of the source tree and build directories.

From a fresh clone in Developer PowerShell, build both runtimes at the same commit. Stop at any error. Use new staging directories.

```powershell
.\Build.bat
xmake config --clean --plat=windows --arch=x64 --mode=release --skyrim_version=latest --yes
xmake build -y -j 4
.\build\windows\x64\release\TPTests.exe
xmake install -y -o distrib-latest
python -B Tools\Player\Pack.py --steam1170 distrib\bin --steam1704 distrib-latest\bin --notices ..\notices --out ..\Gardner-CD-v2.10.0-Windows.zip
```

The packager checks both build IDs, compiles the launcher with the Framework compiler and generates a SHA-256 checksum. `Source/Gardner-source.zip` contains a Git archive of the one committed tree identified in `Files/build.txt`. Branch history is excluded. A rebuild with that exact identity requires a Git checkout of the recorded commit. Review the output and [third-party notices](../../PROVENANCE.md) before sharing. A code signature is separate from the checksum.

For local testing, extract the resulting ZIP into an empty folder and see [START HERE](START%20HERE.txt). Verify both game versions, private invites, party quest sharing, shutdown and save separation on real PCs before considering distribution.
