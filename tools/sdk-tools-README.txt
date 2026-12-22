CDAL SDK: the tools folder
==========================

Looking for CDAL Companion, the app with a window? It is NOT in this folder.
Download CDAL-Companion-<version>-setup.exe from the CDAL releases page
(https://github.com/cdal-dev/CDAL/releases), run it, and start "CDAL Companion"
from the Start menu. Guide: docs/guides/STUDIO.md in this SDK.

What is here:

  cdal-studio.exe       CDAL Companion's COMMAND LINE. It has no window of its own:
                        run it from a terminal, for example
                          cdal-studio scan "C:\path\to\your mod's source"
                        "cdal-studio help" lists every command. Double-clicking it
                        opens CDAL Companion if it is installed, or explains this.
  request-ids.ps1       Ask for new CDAL IDs (docs/guides/REQUEST_IDS.md).
  pack.ps1              Make and check your mod's site pack (docs/guides/PACKS.md),
                        and compare it with an older game version
                        (docs/guides/PACK_REVIEWS.md).
  CDAL.Collector.asi    Used by request-ids.ps1. Only copy it into bin64 when
                        REQUEST_IDS.md tells you to, and delete it afterwards.
  cdal-dump.exe,        Maintainer tools for new game builds. Mod authors
  CDAL.Resolver.asi,    don't need them.
  CDAL.Probe.asi,
  probe-2.03.02.txt
  CDAL.CrashTest.asi    Crashes the game ON PURPOSE, to test crash notes.
                        Never put it in the game's bin64 folder.

Keep the SDK anywhere outside the game folder, for example C:\Mods\CDAL-SDK.
Players install CDAL from CDAL-<version>.zip, not from this SDK.
