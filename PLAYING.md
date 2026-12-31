# Set up Skyrim SE 1.6.1170 for local testing and private co-op

Use the Windows x64 **host** folder layout on each PC and start with a disposable character. Test on one PC first. The [optional private co-op steps](#play-with-one-or-two-friends) come last. The game is only required for play.

## Stage a separate game

Use your own Steam **1.6.1170.0** game files, English voice archive and matching [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444). Close the game and mod managers. Start in the repository root in PowerShell 7 after a clean **1.6.1170** build, `xmake install -o distrib` and the production UI build. Keep this shell open for the steps below.

Choose an existing local folder outside your game, source tree and synced folders. Use a short, plain ASCII path without junctions or symlinks. The script creates `GardnerTrial` there and stops if it exists. Enter paths without surrounding quotes. The game folder and Address Library file are read-only inputs.

```powershell
$ErrorActionPreference = 'Stop'
$stock = (Get-Item -LiteralPath (Read-Host 'Folder containing SkyrimSE.exe')).FullName
$library = Get-Item -LiteralPath (Read-Host 'Path to versionlib-1-6-1170-0.bin')
$parent = (Get-Item -LiteralPath (Read-Host 'Parent folder for this trial')).FullName
$root = Join-Path $parent 'GardnerTrial'
$source = (Get-Item -LiteralPath '.').FullName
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
    $root.StartsWith("$source\", [StringComparison]::OrdinalIgnoreCase) -or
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
function Start-GardnerTrial([string]$folder, [string]$program, [string[]]$options = @(), [hashtable]$session = @{}) {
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
    foreach ($key in 'GARDNER_SESSION_MODE','GARDNER_SESSION_HOST','GARDNER_SESSION_KEY') {
        if ($session.ContainsKey($key)) { $info.Environment[$key] = $session[$key] }
    }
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

## Play with one or two friends

Each person needs their own trial, matching game data and **the same Git commit**. Close the local game and wait for the local server to stop. Keep the PowerShell session above open on each PC. If you restart PowerShell, restore the folder variables, build stamp and function from above without copying files again. The following commands use the same isolated folders and skip the private desktop invite panel.

**Host only.** Create a new directory for the co-op server, separate from the local test. Pick a different new name if it already exists.

```powershell
$coop = "$root\CoopServer"
New-Item -ItemType Directory -Path $coop -ErrorAction Stop | Out-Null
Copy-Item -LiteralPath "$bin\SkyrimTogetherServer.exe","$bin\STServer.dll" -Destination $coop
$config = Start-GardnerTrial $coop 'SkyrimTogetherServer.exe' @('--generate-config')
$config.WaitForExit()
if ($config.ExitCode -ne 0) { throw 'Config generation failed' }
```

Edit the existing entries in `CoopServer\config\STServer.ini`. Running `--generate-config` again resets them.

| Section | Values |
| --- | --- |
| `[GameServer]` | `uPort=10578`, `uMaxPlayerCount=3`, empty `sPassword=` and `sAdminPassword=` |
| `[LiveServices]` | `bAnnounceServer=false` |
| `[Gardner]` | `bSharePartyQuests=true`, `bSeparateWorlds=true` |
| `[Gameplay]` | `bAutoPartyJoin=false`, `bSyncPlayerHomes=false` |

Host mode has no time limit and ignores `uLabLifetimeSeconds`. If you start the server manually, stop it after playing.

Host mode listens on **all IPv4 interfaces**. Use a trusted private network, limit access to your players and keep UDP 10578 off the public internet. Generate a fresh 32-character lowercase hexadecimal key for each session, for example with a password manager generating 16 random bytes as hex. Give it to your guests privately. Keep it out of command history, logs, screenshots and Git.

**Everyone.** Run this once per session. The host chooses `host` and each guest chooses `join`. Enter only the host's private IPv4 address when prompted, with no port.

```powershell
$role = Read-Host 'Type host or join'
if ($role -cnotin 'host','join') { throw 'Choose host or join' }
$session = @{
    GARDNER_SESSION_MODE = $role
    GARDNER_SESSION_KEY = Read-Host 'Private session key' -MaskInput
}
if ($session.GARDNER_SESSION_KEY -cnotmatch '^[0-9a-f]{32}$') { throw 'Check the session key' }
if ($role -eq 'join') {
    $session.GARDNER_SESSION_HOST = Read-Host 'Host IPv4 address'
} else {
    $listener = Start-GardnerTrial $coop 'SkyrimTogetherServer.exe' -session $session
    Start-Sleep -Seconds 2
    if ($listener.HasExited) { throw 'Check the server INI, port and logs' }
}
$gameProcess = Start-GardnerTrial $client 'SkyrimTogether.exe' @('--exePath', "$game\SkyrimSE.exe") -session $session
$session.Clear()
```

Wait for the host to confirm the server is running. Load each character, open the overlay and choose **Connect**. The native client uses the selected session. Form a party in-game. For a fresh session, close the clients and server first, then use a new key. See [FamilySession.h](Code/encoding/Gardner/FamilySession.h) for the protocol checks.

## Check mission sync with two players

Use disposable saves with the same active quest on both machines. These steps are a manual test plan.

1. Have both players type `/missions watch`, then `/missions`. Wait for fresh comparisons. If the overlay reports that it is waiting, check party membership and quest sharing. The `/queststeps` command toggles ordinary dialogue sharing independently.
2. For *Dampened Spirits*, have one player take Sabjorn’s job while the other is away. On each PC, run `/missions TG03` before entering the cellar. Compare the reported steps with each journal. Check the meadery key and poison in each inventory separately.
3. Rejoin the party after a disconnect. Check that an unavailable comparison stays unknown until fresh data arrives. Repeat with the players’ roles reversed.
4. Use `/missions on` to test eligible catch-up beside the speaker. For *A Blade in the Dark*, use `/missions MQ106` to check the local scene and journal. Verify any reported recovery in the game journal before continuing.

For a bug report, include the commit ID, both Skyrim versions, the quest ID and the observed steps on each PC. Omit invites, addresses, save files and personal paths.
