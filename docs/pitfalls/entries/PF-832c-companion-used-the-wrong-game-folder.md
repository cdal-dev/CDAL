# PF-832c: Companion used the wrong game folder for a moment

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-23, found while testing Companion's settings with a second game folder.
- **Builds:** none; this is about CDAL Companion.
- **IDs:** none
- **What broke:** With a game folder the player had chosen, Companion worked on the copy Steam finds for up to a second after it started. After a switch to another folder it kept the old one until the next check was done, and on **Help**, **Set up** and **Live log** it could stay on it. A click in that time would have changed the wrong copy.
- **Root cause:** The pages opened before the saved settings were read, so the first check ran without the chosen folder. Several pages changed the folder on their own and left the old folder's status in place.
- **Fix or workaround:** No page shows before the settings are read. Every page changes the folder through `useGame` in `studio/app/src/lib/store.svelte.ts`, which drops what is known about the old folder at once. An answer about a folder that is no longer chosen is thrown away.
- **Check that catches it now:** `npm run test:store` in `studio/app`, with a slow start and slow answers. It also fails when a page sets the folder itself. The Release workflow runs it.
- **Lessons:** Don't show buttons that change files before the settings that say which files are read. When something is switched, forget the old one first and then ask about the new one.
