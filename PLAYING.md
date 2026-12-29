# Run a local test on Skyrim SE 1.6.1170

This walkthrough uses the Windows x64 **host** layout and a new character. The server listens on this PC only. You can build and run the unit tests without installing a game.

## Stage a separate game

Use your own Steam **1.6.1170.0** game files, English voice archive and matching [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444). Close the game and mod managers. Start in the repository root in PowerShell 7 after a clean **1.6.1170** build, `xmake install -o distrib` and the production UI build. Keep this shell open for the steps below.

Choose an existing local folder outside your game, source tree and synced folders. Use a short, plain ASCII path without junctions or symlinks. The script creates `GardnerTrial` there and stops if it exists. Enter paths without surrounding quotes. The game folder and Address Library file are read-only inputs.

```powershell
$ErrorActionPreference = 'Stop'
$stock = (Get-Item -LiteralPath (Read-Host 'Folder containing SkyrimSE.exe')).FullName
$library = Get-Item -LiteralPath (Read-Host 'Path to versionlib-1-6-1170-0.bin')
$parent = (Get-Item -LiteralPath (Read-Host 'Parent folder for this trial')).FullName
$root = Join-Path $parent 'GardnerTrial'
$game = "$root\Game\GardnerEdition\Alpha-1170"
$client = "$game\Data\SkyrimTogetherReborn"
$userDir = "$root\Profiles\GardnerEdition\Alpha"
$server = "$root\Server"
$bin = (Get-Item -LiteralPath 'distrib\bin').FullName
$ui = (Get-Item -LiteralPath 'Code\skyrim_ui\dist\UI').FullName
$sha = git rev-parse HEAD
if ($LASTEXITCODE -or $sha -notmatch '^[0-9a-f]{40}$') { throw 'Check the Git checkout' }
$stamp = "gardner-lab-$sha"
if (!(Select-String -LiteralPath 'build\BuildInfo.h' -SimpleMatch $stamp -Quiet)) {
    throw 'Reconfigure and rebuild at the current commit'
}
if ((Get-Item -LiteralPath "$stock\SkyrimSE.exe").VersionInfo.FileVersionRaw -ne [version]'1.6.1170.0' -or
    $library.Name -ne 'versionlib-1-6-1170-0.bin') { throw 'Check the game and Address Library versions' }
if ($root -notmatch '^[A-Za-z]:\\[ -~]+$' -or $userDir.Length -gt 165 -or
    $root.StartsWith("$stock\", [StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $root)) {
    throw 'Choose a new, short trial path outside the installed game'
}
New-Item -ItemType Directory -Path $root | Out-Null
foreach ($dir in $client, $server, "$game\Data\Video", "$game\Data\SKSE\Plugins") {
    [IO.Directory]::CreateDirectory($dir) | Out-Null
}
foreach ($name in 'SkyrimSE.exe','steam_api64.dll','bink2w64.dll','Skyrim_Default.ini','Skyrim.ccc') {
    Copy-Item -LiteralPath "$stock\$name" -Destination $game
}
$data = 'Skyrim.esm','Update.esm','Dawnguard.esm','HearthFires.esm','Dragonborn.esm',
        '_ResourcePack.esl','_ResourcePack.bsa','MarketplaceTextures.bsa','Video\BGS_Logo.bik'
$archives = 'Animations','Meshes0','Meshes1','Misc','Sounds','Interface','Shaders','Voices_en0'
$archives += 0..8 | ForEach-Object { "Textures$_" }
$data += $archives | ForEach-Object { "Skyrim - $_.bsa" }
foreach ($name in $data) {
    Copy-Item -LiteralPath "$stock\Data\$name" -Destination "$game\Data\$name"
}
Copy-Item -LiteralPath $library.FullName -Destination "$game\Data\SKSE\Plugins"
Copy-Item -Path 'GameFiles\Skyrim\*' -Destination "$game\Data" -Recurse
Copy-Item -LiteralPath "$bin\SkyrimTogetherServer.exe","$bin\STServer.dll" -Destination $server
Get-ChildItem -LiteralPath $bin -Force | Where-Object {
    $_.Name -notin 'SkyrimTogetherServer.exe','STServer.dll','GardnerPeer.exe' -and
    $_.Name -notlike '*Tests.exe' -and $_.Extension -notin '.pdb','.lib','.exp'
} | Copy-Item -Destination $client -Recurse
Copy-Item -LiteralPath $ui -Destination "$client\UI" -Recurse
foreach ($file in 'SkyrimTogether.exe','TPProcess.exe','EarlyLoad.dll','libcef.dll','UI\index.html','UI\main.js') {
    Get-Item -LiteralPath "$client\$file" | Out-Null
}
```

## Set up the disposable profile

The launcher derives the trial root from its private `USERPROFILE`. Both INIs must point to `GardnerAlphaSaves\`. The stock masters and `_ResourcePack.esl` should load before the two plugins below. Extra plugins can disable quest sharing.

```powershell
$settings = "$userDir\Documents\My Games\Skyrim Special Edition"
$plugins = "$userDir\AppData\Local\Skyrim Special Edition"
foreach ($dir in $plugins, "$userDir\AppData\Roaming", "$userDir\Temp",
         "$settings\GardnerAlphaSaves", "$settings\SKSE", "$settings\Logs") {
    [IO.Directory]::CreateDirectory($dir) | Out-Null
}
$defaults = Get-Content -LiteralPath "$game\Skyrim_Default.ini" -Raw
if ($defaults -cnotmatch '^\[General\]\r?\n' -or $defaults -match 'SLocalSavePath') {
    throw 'Check the stock Skyrim_Default.ini'
}
$header = "[General]`r`nSLocalSavePath=GardnerAlphaSaves\"
$defaults.Replace('[General]', $header) | Set-Content -LiteralPath "$settings\Skyrim.ini" -Encoding ascii
$header | Set-Content -LiteralPath "$settings\SkyrimCustom.ini" -Encoding ascii
'[Display]','bFull Screen=0','bBorderless=0','iSize W=1280','iSize H=720','iVSyncPresentInterval=1',
'[MAIN]','bSaveOnPause=0','bSaveOnTravel=0','bSaveOnWait=0','bSaveOnRest=0' |
    Set-Content -LiteralPath "$settings\SkyrimPrefs.ini" -Encoding ascii
'*SkyrimTogether.esp','*SkyrimTogetherQuestPatches.esp' |
    Set-Content -LiteralPath "$plugins\Plugins.txt" -Encoding ascii
```

## Check the game, then connect locally

Have Steam running in Offline Mode on the same desktop. This example sets environment variables only for child processes. The launcher checks the build stamp, game path, executable location and save overrides before starting.

```powershell
function Start-GardnerTrial([string]$folder, [string]$program, [string[]]$options = @()) {
    $info = [Diagnostics.ProcessStartInfo]::new("$folder\$program")
    $info.WorkingDirectory = $folder
    $info.UseShellExecute = $false
    foreach ($arg in $options) { $info.ArgumentList.Add($arg) }
    foreach ($key in @($info.Environment.Keys)) {
        if ($key -match '^(GARDNER_|OneDrive|SteamAppId$|SteamGameId$)') {
            [void]$info.Environment.Remove($key)
        }
    }
    $info.Environment['USERPROFILE'] = $userDir
    $info.Environment['LOCALAPPDATA'] = "$userDir\AppData\Local"
    $info.Environment['APPDATA'] = "$userDir\AppData\Roaming"
    $info.Environment['TEMP'] = "$userDir\Temp"
    $info.Environment['TMP'] = "$userDir\Temp"
    $info.Environment['GARDNER_ALPHA_BUILD'] = $stamp
    [Diagnostics.Process]::Start($info)
}
$gameProcess = Start-GardnerTrial $client 'SkyrimTogether.exe' @('--exePath', "$game\SkyrimSE.exe")
```

If familiar saves appear, quit without saving and check the profile. Start a new character and finish the introduction offline. Make a manual save and confirm it appears in `$settings\GardnerAlphaSaves`. When the character is in the world, run the following block once. The generated `Server\config\STServer.ini` defaults to UDP 31584, no announcement and a 120-second lifetime.

```powershell
$runner = 'SkyrimTogetherServer.exe'
$config = Start-GardnerTrial $server $runner @('--generate-config')
$config.WaitForExit()
if ($config.ExitCode -ne 0) { throw 'Check the server DLL and runner build tags' }
$listener = Start-GardnerTrial $server $runner
Start-Sleep -Seconds 2
if ($listener.HasExited) { throw 'Check the server logs and port availability' }
Get-NetUDPEndpoint -OwningProcess $listener.Id | Select-Object LocalAddress, LocalPort
```

Expect only `127.0.0.1` on port `31584`. Press **Right Ctrl** or **F2**, choose **Connect**, verify the connection and disconnect. Quit normally. For an early shutdown, create `gardner.stop` in the trial's `Server` folder. Its presence also stops future runs. Keep the entire trial outside Git.

## Before inviting anyone

The steps above cannot accept remote players. A private session needs matching client and server builds from the same commit, compatible game data on each PC and a separate session launcher. This repository does not include the private invite panel or player kit. The host and its server must select `host`, guests select `join` with the host's IPv4 address, and all processes use the same fresh private session key. The host uses UDP 10578, three slots, empty INI passwords and disabled announcements. Keep keys out of files, logs and Git. See [FamilySession.h](Code/encoding/Gardner/FamilySession.h) for the process environment contract.
