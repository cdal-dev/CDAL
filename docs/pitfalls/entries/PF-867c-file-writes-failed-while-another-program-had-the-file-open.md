# PF-867c: File writes failed while another program had the file open

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2027-01-01, by a mod author whose script shares files with its own `.asi`: `bsx.fs.write` failed 13 times in half an hour with "cannot open file".
- **Builds:** any. The code doesn't touch the game.
- **IDs:** none
- **What broke:** `bsx.fs.write` in BSX 0.9.0 failed while another program had any file in the script's `data/` open, not only the one being written.
- **Root cause:** Confirmed by test. For the quota, BSX opened every file in `data/` for reading, and then the old version of the file, without sharing write or delete access. Windows refuses that (error 32) as soon as anyone holds the file with write or delete access, whatever they share. The replacement itself (`MoveFileExW`) is also refused (error 5) while anyone holds the file, even for reading.
- **Fix or workaround:** BSX now opens these files for their attributes only, which sharing doesn't block, and replaces it with a POSIX rename, which works while the others share delete access. Otherwise it retries for just under a second, as before. On BSX 0.9.0, keep the file open in the other program as briefly as possible, and write again on failure.
- **Check that catches it now:** the `filesystem` test in `bsx/lua/tests/host_tests.cpp` writes while another handle holds the file.
- **Lessons:** Ask for only the access you need. A check that needs a file's size must not open its contents.
