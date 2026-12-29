# REDRIVER2 3DS

This directory contains the Nintendo 3DS backend for REDRIVER2.

## Files

- `redriver2_3ds.cpp` starts libctru, configures the runtime, and enters the
  game loop.
- `psyx_3ds_*` files provide the 3DS Psy-X platform layer.
- `assets/` contains the app icon, Home Menu banner image, and banner audio.
- `shims/` contains compatibility headers used by the rebuild.
- `tools/` contains local helper scripts.
- `packaging/` contains metadata for CIA builds.

## Build

```sh
make
```

Build an installable CIA:

```sh
make cia
```

Build options can be overridden from the command line:

```sh
make DRAW_DISTANCE=96 MIN_DRAW_DISTANCE=36 START_DRAW_DISTANCE=64 FOG=1
make QUICK_DRIVE=1
make SMOKE_TEST=1
```

## Windows Helpers

Check the 3DS build environment:

```powershell
.\tools\check_3ds_env.ps1
```

Prepare an SD layout:

```powershell
.\tools\package_sd.ps1 -SdRoot E:\ -DataSource C:\path\to\DRIVER2
```

Extract files from a PlayStation disc image:

```sh
python tools/extract_psx_iso.py C:/path/to/disc.bin --path DRIVER2 --out C:/path/to/output
```

## Game Data

The executable expects the original game data at:

```text
sdmc:/3ds/redriver2/DRIVER2/
```

The CIA contains the program only. Keep the `DRIVER2` data folder on the SD card
when launching the installed title.

## Correctif Old 3DS (décembre 2026)

Le lancement rapide passe désormais par `STATE_GAMESTART`, le chargement du
niveau et son initialisation. La boucle des états ne force plus prématurément
`STATE_GAMELOOP`. `QUICK_DRIVE=0` permet de démarrer par les menus.

Le cache des textures distingue une réservation d'une image valide, conserve
les textures non modifiées entre les images et invalide immédiatement les
pages/palettes modifiées. Ses 128 emplacements représentent au maximum 16 Mio
de pixels RGBA5551, alloués à la demande. Les textures utilisées par la liste
GPU courante restent protégées contre l'éviction. En cas de manque de mémoire,
le compteur `dropped` signale les sommets non soumis.

La cadence vise 30 Hz avec une échéance monotone : le travail de calcul est
inclus dans le budget de 33,33 ms. Les captures GPU et le profilage détaillé sont
désactivés par défaut. Le brouillard, la distance d'affichage, les textures et
la résolution du rendu GPU (400 × 240) conservent leurs paramètres existants.
Le trafic civil et les policiers utilisent maintenant les limites prévues par
chaque mission.

Les coordonnées des polices tiennent compte de leur fenêtre logique et du
remplissage des textures aux puissances de deux. Le shader divise explicitement
les couleurs sur 8 bits par 255, comme le fait le
[shader officiel de citro2d](https://github.com/devkitPro/citro2d/blob/master/source/render2d.v.pica).
Le shader est désormais assemblé et intégré par le Makefile, et les changements
d'options déclenchent la recompilation nécessaire.

Compilation sous Windows :

```powershell
.\tools\build_windows.ps1 -DevkitPro C:\chemin\devkitPro-local -Cia
```

Diagnostic sans captures coûteuses :

```sh
make DIAGNOSTICS=1 GPU_CAPTURE=0
```

`DIAGNOSTICS=1` écrit les mesures dans
`sdmc:/3ds/redriver2/debug.log`. `GPU_CAPTURE=1` ajoute deux captures ponctuelles
qui provoquent des pauses ; ne pas utiliser ce réglage pour mesurer une cadence
stable. La version normale affiche aussi un compteur FPS sur l'écran inférieur.

Un résultat sur Azahar ne certifie pas les performances sur Old 3DS physique.
Il faut encore vérifier la conduite, les collisions, les changements de zone,
les poursuites et la stabilité prolongée sur la console. Ce correctif n'ajoute
pas le décodage des FMV ni les autres fonctions manquantes du portage initial.

## Correctif graphique v2

Les coordonnées V des pages VRAM et des atlas personnalisés sont inversées pour
compenser la lecture des textures du PICA200 de bas en haut. Sans cette conversion,
les polygones lisent d'autres lignes des pages : carrosserie brouillée, portions
de ville dans les nuages et textes illisibles. Le comportement est aussi explicite
dans le [rasteriseur d'Azahar](https://github.com/azahar-emu/azahar/blob/master/src/video_core/renderer_software/sw_rasterizer.cpp).

Le découpage est tourné et inversé comme les sommets : la mini-carte située en bas
à droite n'est plus découpée dans une zone située en haut à droite. Les rectangles
d'effacement et le brouillard suivent cette même convention de coordonnées.
Le mot PSX `0x0000` est transparent à tout indice de palette ; `0x8000` reste un
noir visible. Cette règle est appliquée aux chemins GPU et logiciel.

Les vecteurs de la grille de la mini-carte sont initialisés avant leur chargement
dans le GTE. La compilation utilise `-fno-strict-aliasing` : les macros GTE
réinterprètent des structures de petits entiers sous forme de mots de 32 bits.
Cette option conserve la sémantique attendue par ce code historique sous `-O3`/LTO.

L'écran inférieur de la version normale affiche le compteur FPS et les commandes
principales sur un écran fixe. La sortie détaillée reste réservée au diagnostic.
La CIA v2 porte la version 0.1.1 et la description Homebrew indique « graphics v2 ».

## Distance et chargements v3 (CIA 0.1.2)

Le programme normal démarre dans le menu (`QUICK_DRIVE=0`). La distance adapte
le nombre de cellules parcourues entre 36 et 96, en commençant à 64, selon le
temps de travail hors attente volontaire. L'ancien réglage était 18 cellules.
Il ne s'agit pas d'une distance en mètres ni d'un multiplicateur du rayon.
Les textures et la résolution GPU restent celles de la v2.

La cadence est régulée au moment de la soumission GPU. Sa période est mesurée
sur huit rafraîchissements au premier lancement de partie. Les chargements et
changements d'état réinitialisent l'échéance. Le temps d'attente est exclu du
budget servant à adapter la distance.

Le chargement des régions voisines commence à 13 cellules de la frontière,
contre 5 auparavant, avec les quatre emplacements existants. Un lecteur de
secteurs conserve le fichier de niveau ouvert et dispose de 64 Kio de tampon.
Il ferme le fichier lors des changements de ville. Jusqu'à 64 combinaisons
page/palette déjà chargées sont préparées avant l'entrée en partie ; les autres
restent converties à la demande. Les modifications VRAM/palette invalident
toujours les textures. La conversion 4 bits regroupe deux pixels par écriture.

Pour reproduire les essais :

```sh
make TARGET=redriver2_benchmark BUILD=build-benchmark BENCHMARK=1 DIAGNOSTICS=0 GPU_CAPTURE=0
```

Placer le plan dans `sdmc:/3ds/redriver2/benchmark-plan.csv`. Chaque ligne contient
`id,type,mission,ville,nuit,images,action`, sans en-tête. Type -1 = menus ;
0 = mission de campagne ; les autres types suivent GAMETYPE. Actions : 0 =
aucune, 1 = conduite scriptée, 2 = pause/reprise, 3 = redémarrage.
Les sorties `benchmark-results.csv` et `benchmark-slow.csv` sont écrites entre
les cas. Les captures PPM sont également prises entre les mesures.
La version normale ne lit aucun plan et ne simule aucune commande.

Les mesures portent sur les soumissions GPU dans Azahar configuré Old 3DS,
sans surcadencement. Elles ne mesurent pas directement le balayage LCD et ne
certifient pas la console physique. Les FMV restent désactivées. Consulter le
rapport livré pour la couverture réelle et les baisses de cadence observées.
