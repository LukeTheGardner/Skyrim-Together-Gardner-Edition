# Package Gardner for Windows players

This tool creates a local ZIP. It never publishes a release. The launcher uses .NET Framework 4.8 and runs under the current Windows account. It installs a separate game copy, a fresh save profile, the correct client for the selected runtime and the matching server. Only the **Host** action opens the server. It listens on all IPv4 interfaces on UDP 10578. Use a trusted private network. Hosting has no time limit. Closing Skyrim stops the server. If the launcher exits unexpectedly, Windows removes the session’s `gardner.owner` file and the server shuts down. A manually started server still needs an explicit stop.

Use Python 3.11 or later and the [native and UI toolchain](../../GETTINGSTARTED.md). Commit the intended changes on a local branch. Prepare a folder outside the repository containing the third-party notices for the packages used. Keep proprietary game files, personal data, tokens and previously played installations out of the build directories.

From a fresh clone in Developer PowerShell, build both runtimes at the same commit. Stop at any error. Use new staging directories.

```powershell
.\Build.bat
xmake config --clean --plat=windows --arch=x64 --mode=release --skyrim_version=latest --yes
xmake build -y -j 4
.\build\windows\x64\release\TPTests.exe
xmake install -y -o distrib-latest
python Tools\Player\Pack.py --steam1170 distrib\bin --steam1704 distrib-latest\bin --notices ..\notices --out ..\Gardner-CD-v2.6.2-Windows.zip
```

The packager checks both build IDs, compiles the launcher with the Framework compiler, includes the matching Git history and generates a SHA-256 checksum. Review the branch history and all [third-party notices](../../PROVENANCE.md) before sharing. A code signature is separate from the checksum.

Extract into a new folder for testing. Verify both supported game versions, session invites, shutdown and save separation on real PCs before public release. To inspect the bundled source, run `git clone Source\Gardner.bundle GardnerSource` from the extracted folder.
