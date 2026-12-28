# FFX / FFX-2 HD Remaster at 60 fps (PS4)

Runs Final Fantasy X and Final Fantasy X-2 at 60 frames per second and adds a few options. The game speed stays normal.

**Only for the European version, CUSA01244, with update 1.01.** Other regions and versions do not work.

You need a jailbroken console and your own copy of the game. There are no game files in this download.

Versions: FFX 1.4, FFX-2 1.3.

## Choose one way to install

| | A. Patched update | B. Cheat files |
|---|---|---|
| Both games patched at once | yes | no, one game at a time |
| Needs a cheat tool on the console | no | yes |
| Needs a PC with Python | yes | no |
| To undo | install the original 1.01 update again | switch the cheat off and restart the game |

Use A or B, not both.

### A. Patch your own 1.01 update

Folder `patcher`. You need Python 3 and one extra package:

```
pip install pycryptodome
```

Put your original, fake-signed (fPKG) 1.01 update package into the `patcher` folder, open a command prompt there and run:

```
python ffx60pkg.py build your_update_1.01.pkg ffx60_patch.dat FFX-60fps-1.01.pkg
```

Install the new package over the game like any other update. It has the same version number as the original update, so your
installer may ask whether to replace it (in PS5Upload: the option to reinstall). Keep the original update to be able to go back.

**Patching only the executables.** If you already have the two program files of the 1.01 update, for example to build your
own package:

```
python ffx60pkg.py exe ffx_phyreApp.elf  ffx60_patch.dat new_ffx_phyreApp.elf
python ffx60pkg.py exe ffx2_phyreApp.elf ffx60_patch.dat new_ffx2_phyreApp.elf
```

Then rename the new files back to the original names. They must be the files as they are inside the update package, not
decrypted or converted copies.

The patcher never changes your original file. It refuses anything that is not the untouched 1.01 version.

### B. Cheat files

Folder `cheats`. Both files must be called `CUSA01244.xml`, because FFX and FFX-2 are one title on the console, so only one
of them can be installed at a time:

- `cheats/FFX/CUSA01244.xml` for Final Fantasy X
- `cheats/FFX-2/CUSA01244.xml` for Final Fantasy X-2

Import the file for the game you want to play and leave its entry switched on. It applies by itself a few seconds after the
game starts. The game's launcher may show a message that the patch is for another program; that is normal.

To turn it off, switch the entry off **and restart the game**. Switching it off while FFX is running does not undo it.

## In the game

New rows in the game's own Config menu, kept in your save:

| Option | What it does |
|---|---|
| Frame Rate | 30 or 60 fps |
| Story Mode | half as many random battles, with double rewards |
| Cheat Shortcuts | turns the L3 buttons below on or off |

FFX also asks for these when you start a new game. **An FFX save made without the patch starts at 30 fps: set Frame Rate to
60 FPS in Config once.** FFX-2 starts at 60 fps; its menus and title screen always stay at their original 30 fps.

In FFX-2, a change in Config takes effect when you leave the Config screen.

| Buttons | What it does |
|---|---|
| Options twice, quickly | skips a video |
| L3 + Triangle | battle speed: 2x, 4x, 8x, normal |
| L3 + Square | random battles off or on |
| L3 + Circle | invincible party on or off |

What is switched on is shown at the top right of the screen. Invincible blocks damage, instant death and petrification;
healing still works. In FFX, enemies can still dismiss an aeon.

## Good to know

- Tested on a PS5 (firmware 12.70) with PS5Upload. Not tested on a PS4 or with other cheat tools.
- The patch writes no files of its own and does not use the network. Your choices are kept in your normal game save.

## Source code

The source and a script that builds these files from it are in the folder [`source`](source).

## Credits

- Based on [FFX-60fps](https://github.com/peternguyenst/FFX-60fps), the PC mod by peternguyenst (Apache License 2.0, copy in
  `LICENSE-FFX-60fps.txt`). This is a changed version of that work for the PS4 programs.
- Package format after [LibOrbisPkg](https://github.com/maxton/LibOrbisPkg) by maxton.

Final Fantasy is a trademark of Square Enix. This is an unofficial fan project.
