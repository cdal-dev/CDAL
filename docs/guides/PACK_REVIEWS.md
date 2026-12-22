# Reviews: keep a pack's site on when its function changed

For mod authors with a [site pack](PACKS.md) who come back after a game update and find sites under **Code changed** or **Not found**.

With `"verify": "body"`, a site switches off when anything in its function changed. Often the change has nothing to do with what your mod does there. You look at it once, record a **review**, and the site is `Verified` again on that game version. On every later version where the function still has the code you looked at, the tool accepts it by itself.

You need the pack tool from the CDAL SDK ([PACKS.md](PACKS.md#what-you-need)) and, to compare two versions, a copy of `CrimsonDesert.exe` from before the update. Steam replaces that file, so copy it somewhere before you update the game.

## After a game update

1. Run the tool with the old exe:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\pack.ps1 -Pack C:\src\MyMod\pack -FromImage D:\old\CrimsonDesert.exe
   ```

   The old exe can be of any version your pack already has addresses for, including its reference build. The comparison takes about a minute, and longer for a pack with many hundreds of open sites.
2. Open `reports\<version>.md` in your pack folder. The part **Compared with game build** has two lists:
   - **Carried**: the tool found the site again and nothing in its function changed. Nothing to do.
   - **Needs a look**: each site with the reason, and for changed code both versions side by side.
3. Read the differences. The old version is on the left and the new one on the right:

   ```
   = 0000140C call 0x1200 <Player::Update>        | 0000148C call 0x1240 <Player::Update>
   ~ 00001411 mov rcx, qword ptr [rax + 0x40]     | 00001491 mov rcx, qword ptr [rax + 0x48]
   ```

   | Mark | Meaning |
   |---|---|
   | `=` | The same instruction. Only addresses moved. |
   | `~` | Changed. A reason after `;` means the bytes look the same but lead somewhere else, such as another function or another constant. |
   | `-` | Only in the old version. |
   | `+` | Only in the new version. |

   Ask what your mod relies on there: the registers and arguments at the hook, the bytes it patches, the struct offsets it reads. In the example the field moved from `+0x40` to `+0x48`, so a mod that reads that field needs the new offset too.
4. If the site is fine for your mod, record it, from the SDK's `python` folder ([once first](PACKS.md#without-the-script): `python -m pip install capstone numpy`):

   ```powershell
   python -m cdal_tools pack review C:\src\MyMod\pack --image "<game>\bin64\CrimsonDesert.exe" --site Player::UpdateStamina --note "Only the log text changed."
   ```

   - Add `=0x<address>` after the name when the pattern doesn't find the site: `--site Player::UpdateStamina=0x148C`. The report gives the address it found.
   - Repeat `--site` for several sites with the same note.
   - Write in the note what you checked. You will read it again after a later update.
5. Run the command from step 1 again. The site is now under **Reviewed**, and the files in `dist` have it.
6. Commit the `reviews` folder with your pack.

**A review makes the site `Verified`, and your mod patches bytes on that word.** If your mod needed a change for the new code, ship the new mod and the new pack files together.

To see one function again, with every instruction:

```powershell
python -m cdal_tools pack diff C:\src\MyMod\pack --from-image D:\old\CrimsonDesert.exe --image "<game>\bin64\CrimsonDesert.exe" --site Player::UpdateStamina --all
```

## What the tool accepts by itself

- **The same code as in a review, on any version.** The review holds a fingerprint of the function. When the site's pattern leads to a function with that fingerprint, the site is `Verified`. This needs no old exe.
- **The same code at a place the pattern no longer finds**, with `-FromImage`. The tool matches the functions of the two versions by their strings, class tables and calls. It carries a site only when the function has the same instructions, its calls go to the matching functions, the constants it reads have the same values, and more than a short piece of matching code says it is the right function. When two clues disagree, the site goes on the **Needs a look** list as "not for certain".

A carried site has the status it had on the old version. A site nothing had checked there is `Resolved`, not `Verified`.

What it can't tell: whether a struct your mod reads got a new layout while the function stayed the same, or whether a function your site calls now does something else. Test the feature in the game after an update.

## Good to know

- **Your own review comes first.** It replaces an address the pattern found without a code check. A carried one never does: the report says when they differ. Code that is unchanged since the reference build beats both.
- **"isn't the code its review was recorded for"**: the review file was edited, or belongs to another exe. Record the review again.
- **"sign the pack again on its reference build"**: the pack was signed by a tool from before CDAL 0.6, which read only the first part of a split function. Those sites are `Resolved` until you sign again with the reference build's exe.
- **To take a review back**, delete its entry in `reviews\<version>.json` and run the tool again.
- **After `-Rebase`** the new version is the reference, so its code needs no reviews. The old ones are kept in `reviews-<old version>`.

The file format is in [FORMAT.md](../reference/FORMAT.md#site-pack-reviews).
