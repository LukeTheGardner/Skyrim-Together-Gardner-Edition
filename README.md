# Skyrim Together CD v2.10.0 · Gardner Edition

Play Skyrim Special Edition with one or two friends. Each player keeps their own character, quest journal and saves.

**v2.10.0 is a source release.** [Build the client and server](GETTINGSTARTED.md) from the same Git commit on every PC. The network checks the full commit ID. GitHub’s **Download ZIP** omits the Git metadata needed for matching builds.

Looking for a ready-to-play Windows download? The [older v2.6.2 release](https://github.com/LukeTheGardner/Skyrim-Together-Gardner-Edition/releases/tag/v2.6.2) predates mission comparison and cannot join a v2.10.0 session.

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

## Build and play

You’ll need Windows 10 or 11, your own Steam copy of Skyrim Special Edition **1.6.1170 or 1.7.104**, [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444) and space for a separate game copy.

1. [Clone and compile Gardner](GETTINGSTARTED.md). Keep the four [Tilted libraries](Libraries) included here. No submodule setup is needed.
2. [Set up a local trial on 1.6.1170](PLAYING.md) or [build the Windows launcher and player kit for both versions](Tools/Player/README.md).
3. For a local kit, follow [Start here](Tools/Player/START%20HERE.txt). Finish Helgen, connect on a trusted private network and form a party. Keep invites private.

Launcher-hosted sessions have no time limit. The server stops when the host closes Skyrim. Use a new invite each time.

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
