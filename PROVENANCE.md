# Source revisions and notices

Gardner CD v2.6.2 is a modified snapshot based on [TiltedEvolution v1.8.4](https://github.com/tiltedphoques/TiltedEvolution/tree/54b3a858e228dc8807ed65bc3f9ac3c3f81b610d). The Gardner source revision before preparing this snapshot was `f23eb7565f3976a93d837ae179e55dafcd4d0aa0`. These revision identifiers describe the inputs. The new Git history starts at the prepared snapshot.

The fork changes co-op progression, actor and inventory synchronization, networking, the overlay and the launcher. Release preparation made the host profile and optional diagnostics portable, retained the isolated player setup, anonymized a test fixture, removed obsolete submodule declarations, build caches and upstream release automation, and added build and setup instructions. The upstream [changelog](CHANGELOG.md) records the older project history.

## Bundled source

| Component and notice | Upstream base | Source included before packaging |
| --- | --- | --- |
| [TiltedConnect](Libraries/TiltedConnect/LICENSE) | [e6f57593](https://github.com/tiltedphoques/TiltedConnect/tree/e6f5759364a64462e717db1153781a7eae26a13e) | Gardner `6e17225af0c75bb872b8857233dd543ac9bc200d` |
| [TiltedHooks](Libraries/TiltedHooks/LICENSE) | [d7c175b8](https://github.com/tiltedphoques/TiltedHooks/tree/d7c175b86975679eb05883c097d7eb1c2165226a) | Gardner `90e5ff866978007f94f7f828848c8bc1de25f28c` |
| [TiltedUI](Libraries/TiltedUI/LICENSE) | [0bec46b1](https://github.com/tiltedphoques/TiltedUI/tree/0bec46b174d730832cbe0a10e8162bf6b0d3d66b) | Gardner `7c287c595c7f3abfd8ca184c55adb6168361e33a` |
| [TiltedReverse](Libraries/TiltedReverse/LICENSE) | [55ee3f29](https://github.com/tiltedphoques/TiltedReverse/tree/55ee3f29c62fea247148e57b94ec4941055139ed) | Upstream `55ee3f29c62fea247148e57b94ec4941055139ed` |

The [root license](LICENSE) and all four library notices are preserved. Each of the four library notices says “All Rights Reserved”. No express redistribution permission appears in those files. Confirm the terms for these sources and the separately fetched TiltedCore 0.2.9 dependency before public distribution. Keep the accompanying notices with their respective components.

The Gardner developers also studied SkyrimCoop, Skyrim Together Reborn Enhanced and AllTogether as design references for v2.6. Their archives are not included.
