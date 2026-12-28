# Source code

Everything needed to build the patch yourself. To only play, you do not need this folder: see the [main README](../README.md).

## Build

You need Python 3 and your own original, fake-signed (fPKG) 1.01 update package of CUSA01244.

```
pip install -r requirements.txt
python make.py your_update_1.01.pkg
```

The C compiler comes with the `ziglang` package. The results are in `out`, laid out like the main folder: two cheat files and the
patcher's data file. With the versions in `requirements.txt` they are byte for byte the published ones; the script checks this and
tells you.

`make.py` unpacks the two game programs into `extracted`, and the build writes patched copies into `analysis`. **These are game
files: do not share them.** `.gitignore` keeps them out of the repository.

## What is where

| | |
|---|---|
| `src/ffx60.c` | FFX. Includes the other files in `src`, one per fix or feature |
| `src/x2/x2fps.c` | FFX-2. Includes the other files in `src/x2` |
| `src/ffx60.ld`, `src/x2/x2fps.ld` | addresses of the game functions and variables that are used |
| `tools/build.py`, `tools/x2/build_x2.py` | compile the code, list every changed place in the game and write the patch |
| `*_tab.h`, `x2famlist.h` | generated tables: places inside the battle effect files of the game |

## How it works

The code is linked into unused parts of the game program, and some calls of the game are redirected to it. The game logic still runs
30 times a second. Between two logic steps there is one extra pass that only draws: camera, characters and limbs are moved to the
position in between, and everything that would otherwise advance twice as fast (effects, particles, timers) is held for that pass.

## Not included

- The analysis scripts that made the tables, and the working notes. Some comments mention them (`analysis/...`, `tools/an_...`,
  `PLAN_X2.md`).
- The test helpers (`remote.c`, `lab.c`, `saveswap.c`, `x2rc.c`). The build scripts still have options for them, such as `--remote`
  or `--test17rc`. Those do not work here, and the release does not use them.

## License

Port of [FFX-60fps](https://github.com/peternguyenst/FFX-60fps) by peternguyenst to the PS4 programs, changed and extended. Apache
License 2.0, see [`LICENSE-FFX-60fps.txt`](../LICENSE-FFX-60fps.txt).
