$TITLE

Source:      $SOURCE_COMMIT
Build:       $BUILD_INFO
Shader ABI:  $SHADER_ABI (the executable and the .db0 file belong together)

You need
--------
- A complete S.T.A.L.K.E.R. Anomaly 1.5.3 installation. No game files are included.
$REQUIREMENTS
Included: $INCLUDED

Install
-------
Do this in the Anomaly folder (the one that contains fsgame.ltx).

1. Only before you install such a build for the first time: if the file
   db/mods/00_modded_exes_gamedata.db0 exists, back it up. An original Anomaly
   does not have it. The command keeps a backup that you already have:
     $BACKUP_COMMAND
2. Unpack the archive into the Anomaly folder:
     $UNPACK_COMMAND

This adds these files to the folder "bin", and adds or replaces
db/mods/00_modded_exes_gamedata.db0:
     $EXECUTABLE $INCLUDED licenses

Start
-----
In the Anomaly folder:
     $START_COMMAND

The log is in appdata/logs.

Go back
-------
If you made a backup, copy it to its old place:
     $RESTORE_COMMAND
If there was no file to back up, delete db/mods/00_modded_exes_gamedata.db0.
Then delete the files that this archive added to the folder "bin".

Report a crash
--------------
Name the source commit above. The artifact "...-symbols" of the same run has the
debug symbols. $SYMBOLS_HINT
