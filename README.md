# Skyrim Together CD v2.6.2 · Gardner Edition

Play Skyrim Special Edition with one or two friends. Each player keeps their own character, quest journal and saves. Gardner changes how the game handles shared quests, loot and combat.

## Install and play

**[Download Gardner v2.6.2 for Windows](https://github.com/LukeTheGardner/Skyrim-Together-Gardner-Edition/releases/download/v2.6.2/Gardner-CD-v2.6.2-Windows.zip)** · [Release notes and checksum](https://github.com/LukeTheGardner/Skyrim-Together-Gardner-Edition/releases/tag/v2.6.2)

The player ZIP includes the launcher and server. GitHub’s green **Code → Download ZIP** button only downloads developer files.

You’ll need Windows 10 or 11, your own Steam copy of Skyrim Special Edition **1.6.1170 or 1.7.104**, and [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444). Gardner keeps your co-op game and saves separate, so you’ll need space for another copy of Skyrim.

1. **Extract the whole ZIP** and open **Gardner.exe**. Keep the extracted folder for next time.
2. **Check the game and Address Library** the launcher found. If either is missing, click **Browse**. For Address Library, extract its download and choose the file named on screen.
3. **Click Install Gardner.** Once it finishes, open Steam in Offline Mode and choose **Play solo**. Start a new character and finish Helgen.

## Play with friends

Everyone needs the same Gardner download and a connection to the same private network.

- **Hosting?** Choose **Host → Copy invite and host**. Paste the invite into a private message to your friends.
- **Joining?** Choose **Join**, paste the invite and start Skyrim.
- **Everyone** loads a character outside Helgen, presses **F2** or **Right Ctrl**, chooses **Connect** and forms a party.

There’s no time limit. The server starts automatically and stops when the host closes Skyrim. Use a new invite next time. Keep the invite private and use a trusted network.

The original Reborn client and earlier private builds can’t join this version. For stock Reborn, use the [original setup guide](https://wiki.tiltedphoques.com/tilted-online/guides/getting-started).

## Building Gardner yourself

Players can skip these guides. Developers can [build the mod and server](GETTINGSTARTED.md), [package the player download](Tools/Player/README.md) or [test manually on 1.6.1170](PLAYING.md).

<details>
<summary>Developer notes and source folders</summary>

Build every client and the server from the same Git commit. The server checks the full commit ID, even when two builds both display v2.6.2. The original private builds have a different ID.

Keep the four [Tilted libraries](Libraries) included here. TiltedConnect, TiltedHooks and TiltedUI have Gardner changes. No submodule setup is needed.

| Area | Source |
| --- | --- |
| Game | [Client](Code/client) · [Launcher](Code/immersive_launcher) · [Early loader](Code/immersive_elf) |
| Networking | [Messages](Code/encoding) · [Gardner rules](Code/encoding/Gardner) |
| Hosting | [Server](Code/server) · [Server runner](Code/server_runner) |
| In-game menus | [Interface](Code/skyrim_ui) · [Overlay helper](Code/tp_process) |
| Assets and tests | [Mod files](GameFiles/Skyrim) · [Tests](Code/tests) |

See the [coding guidelines](CODE_GUIDELINES.md) before contributing. For bug reports, include the commit, Skyrim version, steps and what each player saw. Remove names, IP addresses, private paths and session keys from logs.

</details>

## Credits and license

Gardner Edition is an **unofficial, modified fork** of [Skyrim Together Reborn v1.8.4](https://github.com/tiltedphoques/TiltedEvolution/tree/54b3a858e228dc8807ed65bc3f9ac3c3f81b610d) by Tilted Phoques and contributors.

The original [license](LICENSE) covers GPL-3.0-or-later and includes a separate notice for launcher code derived from CitizenFX. The bundled libraries have [their own notices](PROVENANCE.md).
