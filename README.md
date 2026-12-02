# libretro-switch

A small, self-contained libretro frontend for Nintendo Switch homebrew. Each build packs **one emulator core** into its own `.nro`, with its own ROM folder, so there are no menus to dig through: launch the app, pick a game, play.

It builds from the same source for:

- **Switch 1** (Erista / Mariko / OLED) using libnx: **tested and working**
- **Switch 2** using libounce / OunceVK under kaiHEN: **build target in place, not yet tested on hardware**

by eradicatinglove

---

## Systems

| System | Core | App | ROM folder | File types |
|---|---|---|---|---|
| Sega Genesis / Mega Drive | Genesis Plus GX | `genesis.nro` | `sdmc:/roms/genesis/` | `.md` `.gen` `.bin` `.smd` `.sg` |
| Super Nintendo | Snes9x | `snes.nro` | `sdmc:/roms/snes/` | `.sfc` `.smc` `.fig` `.swc` |
| NES / Famicom | FCEUmm | `nes.nro` | `sdmc:/roms/nes/` | `.nes` `.unf` `.fds` |
| Game Boy / Game Boy Color | Gambatte | `gb.nro` | `sdmc:/roms/gb/` | `.gb` `.gbc` `.sgb` |
| Arcade (Neo Geo, CPS1/2/3 and more) | FinalBurn Neo | `arcade.nro` | `sdmc:/roms/arcade/` | `.zip` `.7z` |

Tested on Switch 1: Genesis, SNES, and arcade (Metal Slug 3 on Neo Geo, Street Fighter III: 3rd Strike on CPS3).

---

## Installing

1. Copy the `.nro` files you want to `sdmc:/switch/`.
2. Create the ROM folders from the table above and put your games in them.
3. Create an empty `sdmc:/retro/` folder. It's used as the cores' system folder, and saves go in `sdmc:/retro/saves/<system>/`.
4. Launch the app from the homebrew menu and pick a game.

SD card layout:

```
sdmc:/
├── switch/
│   ├── genesis.nro
│   ├── snes.nro
│   ├── nes.nro
│   ├── gb.nro
│   └── arcade.nro
├── roms/
│   ├── genesis/
│   ├── snes/
│   ├── nes/
│   ├── gb/
│   └── arcade/        <- game zips + neogeo.zip + any parent zips
└── retro/
    └── saves/         <- created automatically, one folder per system
        ├── genesis/   <- <rom name>.srm
        ├── snes/
        ├── nes/
        ├── gb/
        └── arcade/
```

---

## Controls

**Game list**

| Button | Action |
|---|---|
| Up / Down | Move 1 (hold to keep scrolling) |
| Left / Right | Back / forward 15 (hold to keep jumping) |
| A | Start the game |
| + | Quit |

**In game**

| Switch | Game |
|---|---|
| D-pad / left stick | D-pad |
| A / B / X / Y | Face buttons |
| L / R | Shoulder buttons (SNES, arcade) |
| + | Start |
| − | Select / Coin (arcade) |
| **Hold + and − for about 1 second** | Save and exit to the homebrew menu |

ZL + ZR are left free so overlay menus like Ultrahand / Tesla can open mid-game (for example, to overclock).

---

## Saves

Battery saves work the way they did on the original hardware: save inside the game (a Pokémon Center, a Zelda save screen, and so on) and it's written to `sdmc:/retro/saves/<system>/<rom name>.srm` (for example `saves/gb/Tetris.srm`). Each system has its own folder, so games with the same name on different systems never overwrite each other.

- It's loaded automatically the next time you start that game.
- It autosaves about every 30 seconds while you play.
- It's saved again when you exit with **+ and −**. Use that instead of the HOME button so the last save is always written.

Games with no battery save (most arcade games, Super Mario Bros. 3) simply have nothing to save.

---

## Arcade (FinalBurn Neo) notes

- **Don't unzip arcade games.** Each `.zip` is the full romset, and FBNeo reads it directly.
- **Vertical games are rotated automatically.** Upright arcade games like 1942 are turned the right way and shown at their original 3:4 shape, with black bars on the sides.
- **BIOS and parent sets go in the same folder.** Neo Geo games need `neogeo.zip`. Clone sets need their parent zip too. BIOS zips appear in the game list; just don't launch them.
- **The romset version must match the FBNeo version you built. The current build in release is 1.0.0.3. ** "Missing files" or "romset not found" almost always means the set is from a different FBNeo version. Use a set that matches a current FBNeo DAT.

---

## Known limitations

- **Console ROMs must be uncompressed.** Only the arcade core reads zips.
- **Sega CD isn't supported.** Genesis Plus GX is built with CD/CHD support turned off; cartridge games only.
- **One system per app,** by design. A Genesis build can't play SNES games.

---

## Building from source

### Requirements

- Linux (or WSL2) with **devkitPro**: `devkitA64`, `libnx`, `switch-tools`
- Switch portlibs for graphics: `switch-mesa` (provides GLESv2 / EGL / glapi / drm_nouveau)
- `git` and `make`
- For Switch 2 only: **ounce-devkit** (see [Building for Switch 2](#building-for-switch-2))

```sh
sudo dkp-pacman -S switch-dev switch-mesa
```

### Project layout

```
libretro-switch/
├── Makefile
├── build_all.sh                     # builds every core into out/
├── source/
│   ├── main.cpp                     # the frontend
│   └── libretro.h                   # libretro API header (from any core repo)
├── icon.jpg                         # fallback app icon
├── icons/                           # per-app icons, named after the app
│   ├── genesis.jpg  snes.jpg  nes.jpg  gb.jpg  arcade.jpg
├── libretro_common_fs.a             # built in step 1
├── genesis_plus_gx_libretro_libnx.a # built in step 2
├── snes9x_libretro_libnx.a
├── fceumm_libretro_libnx.a
├── gambatte_libretro_libnx.a
└── fbneo_libretro_libnx.a
```

Icons must be **256×256 baseline JPEG**. If an app has no matching icon in `icons/`, it uses `icon.jpg`.

### Step 1: build the libretro-common helper archive (one time)

The cores are built as static libraries, which leaves out some libretro-common helpers (file streams, paths, zip/inflate, directory listing) that RetroArch usually provides. This step builds them into `libretro_common_fs.a`. One archive covers every core.

```sh
cd ~
git clone --depth 1 https://github.com/libretro/libretro-common
LC=~/libretro-common
PFX=$DEVKITPRO/devkitA64/bin/aarch64-none-elf-
FLAGS="-O2 -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ffunction-sections -D__SWITCH__ -I$LC/include -I$DEVKITPRO/portlibs/switch/include"

rm -rf /tmp/lc && mkdir -p /tmp/lc && cd /tmp/lc
for f in streams/file_stream_transforms streams/file_stream vfs/vfs_implementation \
         compat/fopen_utf8 encodings/encoding_utf compat/compat_strl \
         file/file_path file/file_path_io string/stdstring \
         encodings/encoding_deflate encodings/encoding_crc32 file/retro_dirent; do
  ${PFX}gcc $FLAGS -c "$LC/$f.c" -o "$(basename "$f").o" && echo "ok: $f" || echo "FAIL: $f"
done

rm -f ~/libretro-switch/libretro_common_fs.a          # always rebuild fresh
${PFX}ar rcs ~/libretro-switch/libretro_common_fs.a /tmp/lc/*.o
```

Always delete the old archive before running `ar`. `ar rcs` only adds files, so leftover objects can cause "multiple definition" link errors.

If a later link fails with an undefined libretro-common symbol, find the file that defines it, add it to the loop, and rebuild the archive:

```sh
grep -rln '<symbol_name>' ~/libretro-common --include='*.c'
```

### Step 2: build the cores

Each core is built as a static library (`platform=libnx`) and copied into the project folder. This only needs redoing when you update a core.

**Genesis Plus GX** (CD/CHD off, which avoids extra link errors and isn't needed for cartridges):
```sh
cd ~ && git clone https://github.com/libretro/Genesis-Plus-GX
cd Genesis-Plus-GX
make -f Makefile.libretro platform=libnx HAVE_CHD=0 -j$(nproc)
cp genesis_plus_gx_libretro_libnx.a ~/libretro-switch/
cp libretro.h ~/libretro-switch/source/   # if you don't have it yet
```
If anything still references `rf*` symbols, add `HAVE_CDROM=0` to the same line.

**Snes9x** (its Makefile is in the `libretro/` subfolder):
```sh
cd ~ && git clone https://github.com/libretro/snes9x
cd snes9x/libretro
make platform=libnx -j$(nproc)
cp snes9x_libretro_libnx.a ~/libretro-switch/
```

**FCEUmm (NES):**
```sh
cd ~ && git clone https://github.com/libretro/libretro-fceumm
cd libretro-fceumm
make -f Makefile.libretro platform=libnx -j$(nproc)
cp fceumm_libretro_libnx.a ~/libretro-switch/
```

**Gambatte (Game Boy / Color):**
```sh
cd ~ && git clone https://github.com/libretro/gambatte-libretro
cd gambatte-libretro
make -f Makefile.libretro platform=libnx -j$(nproc)
cp gambatte_libretro_libnx.a ~/libretro-switch/
```

**FinalBurn Neo (arcade).** This one takes a long time. FBNeo includes `<sys/mman.h>`, which libnx doesn't have, so create a small stand-in header first. The code path that uses it is never run by arcade games.

```sh
mkdir -p ~/fbneo_shim/sys
cat > ~/fbneo_shim/sys/mman.h <<'H'
#pragma once
#include <sys/types.h>
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 2
#define MAP_FAILED ((void*)-1)
static inline void* mmap(void*a,size_t l,int p,int f,int fd,off_t o){(void)a;(void)l;(void)p;(void)f;(void)fd;(void)o;return MAP_FAILED;}
static inline int munmap(void*a,size_t l){(void)a;(void)l;return 0;}
H

cd ~ && git clone https://github.com/libretro/FBNeo
cd FBNeo/src/burner/libretro
CPATH=$HOME/fbneo_shim make platform=libnx -j$(nproc)
cp fbneo_libretro_libnx.a ~/libretro-switch/
```

`CPATH` adds the stand-in header to the include path without editing FBNeo's Makefiles.

If a core's `make` says the Makefile doesn't exist, find it and build from that folder:
```sh
find ~/<repo> -iname 'makefile*'
```

### Step 3: build the apps

**All at once:**
```sh
cd ~/libretro-switch
./build_all.sh              # Switch 1
./build_all.sh SWITCH2=1    # Switch 2
```
Every app ends up in `out/`, ready to copy to `sdmc:/switch/`.

**One core at a time:** pick the core with `CORE=`. **Run `make clean` whenever you switch to a different core**, because the ROM folder is compiled into the app and `make` won't notice the change on its own.

```sh
cd ~/libretro-switch
make clean && make CORE=genesis   # -> genesis.nro  (also the default: plain `make`)
make clean && make CORE=snes9x    # -> snes.nro
make clean && make CORE=nes       # -> nes.nro
make clean && make CORE=gb        # -> gb.nro
make clean && make CORE=fbneo     # -> arcade.nro
```

`make clean` only removes build output (`build/`, `.nro`, `.nacp`, `.elf`). Your core `.a` files and `libretro_common_fs.a` are kept, as they should be.

### Building for Switch 2

Switch 2 builds use **libounce** (a libnx-compatible library for Switch 2) and **OunceVK** (graphics) from ouncebrew's ounce-devkit, and run under the kaiHEN homebrew environment.

**Option A: Docker (recommended; leaves your Switch 1 devkitPro untouched)**
```sh
git clone https://github.com/ouncebrew/ounce-devkit
cd ounce-devkit && docker build -t ounce-devkit .

cd ~/libretro-switch
docker run --rm -v "$PWD:/build/${PWD##*/}" -w "/build/${PWD##*/}" ounce-devkit \
  sh -c 'make clean && make CORE=genesis SWITCH2=1'
```

Optional alias, so `make2 CORE=snes9x` builds the Switch 2 version from any project folder:
```sh
alias make2='docker run --rm -v "$PWD:/build/${PWD##*/}" -w "/build/${PWD##*/}" ounce-devkit make SWITCH2=1'
```
Run `make2 clean` before `make2 CORE=<core>` when switching cores, same as the Switch 1 build.

**Option B: install into devkitPro**
```sh
cd ounce-devkit && sh install.sh
```
This adds the `[ounce]` pacman repo and installs into `$DEVKITPRO/libounce` and `$DEVKITPRO/portlibs/switch2`. It doesn't touch `libnx/` or `portlibs/switch/`, but it can upgrade shared packages such as `devkitA64`. Back up `/opt/devkitpro` first, or check with `dkp-pacman -Sp --needed libounce ouncevk libkaihen` before installing.

**Switch 2 notes (untested)**
- For best results, rebuild the cores and `libretro_common_fs.a` with the Switch 2 toolchain rather than reusing the Switch 1 `.a` files.
- Copy the Switch 2 `.nro` to `sdmc:/switch/` and launch it from kaiHEN's homebrew menu.
- kaiHEN currently doesn't support firmware 23.5.0.

---

## Troubleshooting

| Problem | Fix |
|---|---|
| App opens the wrong ROM folder | You switched cores without cleaning. Run `make clean && make CORE=<core>`. |
| `undefined reference to rf…` / `path_…` / `rinflate_…` at link | Missing libretro-common file. Add it to the step 1 loop and rebuild the archive fresh. |
| `multiple definition of …` at link | Old objects left in `libretro_common_fs.a`. `rm` it and rebuild. |
| `sys/mman.h: No such file or directory` (FBNeo) | Build FBNeo with `CPATH=$HOME/fbneo_shim`. See step 2. |
| Arcade game says files are missing | Romset doesn't match your FBNeo version, or BIOS/parent zip missing from `sdmc:/roms/arcade/`. |
| Console game won't show in the list | Check the file type against the table, and unzip it. Only arcade uses zips. |
| Save didn't stick | Save inside the game first, then exit with + and − (not HOME). |

---

## Credits and licenses

- [libretro](https://www.libretro.com/) for the API and libretro-common
- Core authors: Genesis Plus GX (Eke-Eke and contributors), Snes9x team, FCEUmm contributors, Gambatte (sinamas and contributors), FinalBurn Neo team
- [devkitPro](https://devkitpro.org/) and switchbrew for devkitA64 and libnx
- [ouncebrew](https://github.com/ouncebrew) for kaiHEN, libounce and OunceVK

Each core keeps its own license. Genesis Plus GX, Snes9x and FinalBurn Neo are **non-commercial** licenses, and FCEUmm and Gambatte are GPLv2. Builds that include those cores can't be sold. Check each core's repository before redistributing.

No games or BIOS files are included. Use your own legally obtained dumps.
