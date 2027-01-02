# REDRIVER-2-Port-3DS


## A Nintendo 3DS Port of REDRIVER 2

- This port requires a copy of **Driver 2 (PS1)**. Copy the game files to:
- *SD/3ds/redriver2/Driver2*
- If the folder does not exist, create it manually.
 
 ## V.1.1 features :

- Full game playable at about 10 fps
- Runs on Old 3DS

## V.1.5 features

- Full game playable at about 30 fps
- Runs at 30 fps on Old 3ds

# How to install and launch REDRIVER 2 3DS

## Requirements

* A modded Nintendo 3DS with Homebrew Launcher.
* A copy of **Driver 2 (PS1)**.
* The REDRIVER 2 3DS port files.

## Installation

## 1. Prepare the files

- The program `REDRIVER2-o3ds-v51.cia` for installation with FBI, or a compatible `.3dsx` file for the Homebrew Launcher if available in your package.
- The full Driver 2 data from your game copy, in a `DRIVER2` folder compatible with the port. The CIA alone does not include this data.
- An SD card with enough free space, and a computer to copy the files to it.

Keep a backup of the SD card before replacing an old version, especially the `config.dat` and `progress.dat` files in `3ds/redriver2/` if they exist.

## 2. Prepare the Game Data

1. Unzip the ZIP file on your computer.
2. Open `Convertir.bat` and select your disk image. A `.cue` file alone does not contain the data.
3. The script creates `REDRIVER2_SD/3ds/redriver2/DRIVER2/` next to the script. If it finds a `DRIVER2` folder at the root of the disk, it extracts that; otherwise, it extracts the root of the disk.
4. Check the contents before copying. This tool extracts the raw files and does not convert internal formats. A PS1 image may not contain the PC files expected by this port. If the files below are missing, you need to get the compatible data from your copy of the game. Renaming files is not enough.

The startup checks specifically look for these files, in addition to other data
necessary game files for the missions. ```text DRIVER2/ DATA/FEFONT.BNK GFX/FONT2.FNT GFX/LOADCHIC.TIM GFX/LOADHAVA.TIM GFX/LOADVEGA.TIM GFX/LOADRIO.TIM GFX/SPLASH1N.TIM or SPLASH1P.TIM LANG/EN_GAME.LTXT LANG/EN_MISSION.LTXT LEVELS/CHICAGO.LEV LEVELS/HAVANA.LEV LEVELS/VEGAS.LEV LEVELS/RIO.LEV ``` Keep the entire data folder, including the other files and subfolders. The above files are not an exhaustive list of the game. ## 3. Copy to the SD 1. Turn off the console before removing the SD card, then insert it into your computer. 2. Copy the contents of `REDRIVER2_SD` to the root of the SD, or manually create the following structure. ```text SD:/ 3ds/ redriver2/ DRIVER2/ DATA/ GFX/ LANG/ LEVELS/ config.dat (if already present) progress.dat (if already present) ``` Avoid `DRIVER2/DRIVER2/` and `DRIVER2/data/DRIVER2/`. The program reads directly from `SD:/3ds/redriver2/DRIVER2/`. ## 4. Install the program ### With a CIA 1. Copy the Old 3DS `.cia` to the SD, for example in
`cias/`. 2. Properly eject the SD and put it back in the console. 3. Open FBI, select **SD**, then `cias/` and the CIA file. 4. Choose the CIA installation option. Keep the file if you want to keep it on the SD. 5. Go back to the HOME menu and launch REDRIVER2. The data is still needed on the SD after installation. ### With a 3DSX file 1. Copy the provided `.3dsx` to `SD:/3ds/redriver2/`. 2. Eject the SD, put it back in the console, and launch the Homebrew Launcher. 3. Select REDRIVER2. Make sure you’re using the correct copy if multiple versions are installed.

## 3. Copy to the SD

1. Turn off the console before removing the SD card, then insert it into your computer.
2. Copy the contents of `REDRIVER2_SD` to the root of the SD, or manually create the following folder structure : `SD:/3ds/redriver2/DRIVER2/`

## 4. Install the Program

### Using a CIA

1. Copy the Old 3DS `.cia` to the SD card, for example into `cias/`.
2. Safely eject the SD card and put it back in the console.
3. Open FBI, select **SD**, then `cias/` and the CIA file.
4. Choose the CIA installation option. Keep the file if you want to keep it on the SD card.
5. Go back to the HOME menu and launch REDRIVER2. The data is still needed on the SD card after installation.

### Using a 3DSX File

1. Copy the provided `.3dsx` into `SD:/3ds/redriver2/`.
2. Eject the SD card, put it back in the console, and launch the Homebrew Launcher.
3. Select REDRIVER2. Make sure you’re using the correct copy if multiple versions are installed.

## LEGAL NOTICE : 

- Im not affiliated with Reflection or Ubisoft, This project does not include any copyrighted game files. 
- You must provide your own copy of the game to play.
- This project is free, and I don't make any money from it.
  
## CREDITS :
- Port by Enderscream ( It's me )
- (sorry for my English)
- If you use or modify this project, please credit me by mentionning Enderscream

## BUGS
Found a bug?  
Thanks for opening an Issue by specifying your 3DS model, the port version, and what happened.

----
**Enderscream™**




