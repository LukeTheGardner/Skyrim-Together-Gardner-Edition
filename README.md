# Skyrim Together CD v2.6.2 · Gardner Edition

Gardner Edition is an **unofficial, modified fork** of [Skyrim Together Reborn / TiltedEvolution v1.8.4](https://github.com/tiltedphoques/TiltedEvolution/tree/54b3a858e228dc8807ed65bc3f9ac3c3f81b610d) by Tilted Phoques and contributors. It focuses on private co-op for up to three people. Each character keeps a separate journal and saves. The fork also changes how clients share quest actions, loot, combat targets and movement.

This repository contains the **developer source** for the Windows x64 client, overlay and dedicated server. You can compile and run the unit tests without Skyrim. Playing requires your own compatible game, a matching Address Library and an isolated profile. The private desktop installer, saves, session keys and game are excluded.

## Start here

1. **[Build from a Git clone](GETTINGSTARTED.md)** with Visual Studio 2022, xmake, Node.js and pnpm. Use the 1.6.1170 target for the local setup.
2. **[Set up an isolated game and server](PLAYING.md)** after the build and tests pass. The launcher checks its profile and build ID before it starts.
3. Build all clients and the server from **the same Git commit**. The server checks the full commit ID. Original v2.6.2 private binaries, other revisions and stock Reborn builds are incompatible with this source snapshot.

The four Tilted libraries are included as ordinary directories. TiltedConnect, TiltedHooks and TiltedUI contain Gardner changes. **Keep these copies** when building. No submodule commands are required.

## Where to work

| Area | Source |
| --- | --- |
| Client sync and game integration | [Client](Code/client) · [Launcher](Code/immersive_launcher) · [Early loader](Code/immersive_elf) |
| Networking and session rules | [Protocol](Code/encoding) · [Gardner rules](Code/encoding/Gardner) · [Libraries](Libraries) |
| Hosting | [Server](Code/server) · [Server runner](Code/server_runner) |
| Overlay | [Angular UI](Code/skyrim_ui) · [CEF helper](Code/tp_process) |
| Mod assets and tests | [Game files](GameFiles/Skyrim) · [Tests](Code/tests) |

When reporting a bug, include the commit, game version, number of players, steps and what each player saw. Remove account names, IP addresses, session keys and private paths from logs. Use [the coding guidelines](CODE_GUIDELINES.md) for contributions. This snapshot has no active GitHub Actions workflows or automatic releases.

## Credits and license

The original [LICENSE](LICENSE) describes GPL-3.0-or-later and a separate launcher notice for code derived from CitizenFX. Thanks to Tilted Phoques, the Skyrim Together contributors and the authors of the libraries used by this fork. See [source revisions and notices](PROVENANCE.md) for the included libraries' separate terms and the changes in this snapshot.
