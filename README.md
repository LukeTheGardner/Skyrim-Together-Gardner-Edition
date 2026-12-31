# Skyrim Together CD v2.10.0 · Gardner Edition

Play Skyrim Special Edition with one or two friends. Each player keeps their own character, quest journal and saves.

**[Download Gardner CD v2.10.0 for Windows](https://github.com/LukeTheGardner/Skyrim-Together-Gardner-Edition/releases/download/v2.10.0/Gardner-CD-v2.10.0-Windows.zip)** · [SHA-256 checksum](https://github.com/LukeTheGardner/Skyrim-Together-Gardner-Edition/releases/download/v2.10.0/Gardner-CD-v2.10.0-Windows.sha256) · [Release notes](https://github.com/LukeTheGardner/Skyrim-Together-Gardner-Edition/releases/tag/v2.10.0)

## Install and play

Get **Gardner-CD-v2.10.0-Windows.zip** from the link above. It includes the launcher, both supported client builds and the server. GitHub’s **Code → Download ZIP** button downloads the developer files.

1. Have your Steam copy of Skyrim Special Edition **1.6.1170 or 1.7.104** and matching [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444) ready. You’ll need Windows 10 or 11 and space for another copy of the game.
2. Extract the whole ZIP and open **Gardner.exe**. Check both paths and select **Install Gardner**. Keep the extracted folder for next time. The new `CD-2.10.0` installation has its own saves.
3. Open Steam in Offline Mode. Choose **Play solo** and finish Helgen with a new character.

## Play with friends

Everyone needs this same Windows download and a trusted private network.

- **Host** — choose **Host → Copy invite and host**. Send the invite privately to your friends.
- **Guests** — choose **Join**, paste the invite and start Skyrim.
- **Everyone** — load a character outside Helgen, press **F2** or **Right Ctrl**, choose **Connect** and form a party.

Launcher-hosted sessions have no time limit. Closing Skyrim on the host PC stops the server. Use a fresh invite for each session and keep UDP 10578 off the public internet.

## Mission sync

When a party member gets ahead, Gardner compares recent journal entries in the background. The [catalog](Code/encoding/Gardner/GeneratedMissions.h) covers 509 quests. Comparison alone never advances a quest. Only a small set of reviewed dialogue steps can be recovered, and those still require a matching conversation and the usual quest checks.

With both characters loaded and in the same party, use the in-game chat.

| Command | What it does |
| --- | --- |
| `/missions` | Show the current mode, fresh comparisons and differences. |
| `/missions TG03` | Check *Dampened Spirits*, including the meadery key and poison. |
| `/missions MQ106` | Check *A Blade in the Dark* and see which local step may be missing. |
| `/missions watch` | Compare journals and show hints only. |
| `/missions on` | Enable comparison and eligible dialogue catch-up near the speaker. |
| `/missions off` | Turn off mission comparison and catch-up. |

Regular party dialogue sharing has its own `/queststeps` setting. Use fresh test saves when trying a new build.

## Build from source

To match the Windows download, clone the repository and run `git checkout v2.10.0` before building. The client and server must have the same full Git commit ID. Source ZIPs omit the Git metadata needed for matching builds.

- [Compile the client and server](GETTINGSTARTED.md). The four [Tilted libraries](Libraries) are included.
- [Test a local build on 1.6.1170](PLAYING.md) or [package the Windows launcher for both versions](Tools/Player/README.md).

For stock Skyrim Together Reborn, use the [original setup guide](https://wiki.tiltedphoques.com/tilted-online/guides/getting-started).

## Source guide

| Area | Source |
| --- | --- |
| Game | [Client](Code/client) · [Launcher](Code/immersive_launcher) · [Early loader](Code/immersive_elf) |
| Quests | [Journal comparison](Code/client/Services/Generic/MissionService.cpp) · [Step handling](Code/client/Services/Generic/StepService.cpp) · [Party relay](Code/server/Services/QuestService.cpp) |
| Networking | [Messages](Code/encoding) · [Gardner rules](Code/encoding/Gardner) |
| Hosting | [Server](Code/server) · [Server runner](Code/server_runner) |
| In-game menus | [Interface](Code/skyrim_ui) · [Overlay helper](Code/tp_process) |
| Assets and tests | [Mod files](GameFiles/Skyrim) · [Tests](Code/tests) |

See the [coding guidelines](CODE_GUIDELINES.md) before contributing. For bug reports, include the commit, Skyrim version, steps and what each player saw. Remove names, IP addresses, private paths and session keys from logs.

## Credits and license

Gardner Edition is an **unofficial, modified fork** of [Skyrim Together Reborn v1.8.4](https://github.com/tiltedphoques/TiltedEvolution/tree/54b3a858e228dc8807ed65bc3f9ac3c3f81b610d) by Tilted Phoques and contributors.

The original [license](LICENSE) covers GPL-3.0-or-later and includes a separate notice for launcher code derived from CitizenFX. The bundled libraries have [their own notices](PROVENANCE.md).
