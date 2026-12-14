<div align="center">

```
 #   #  #   #  ####   ####    ###    ####  #####  #   #
 #   #   # #   #   #  #   #  #   #  #      #      ##  #
 #####    #    #   #  ####   #   #  # ###  ####   # # #
 #   #    #    #   #  #  #   #   #  #   #  #      #  ##
 #   #    #    ####   #   #   ###    ####  #####  #   #
```

**Un système d'exploitation x86-64 écrit à partir de zéro.**
Pas de Linux, pas de BSD, pas de libc. Juste du C, de l'assembleur, et beaucoup de redémarrages dans QEMU.

*Le dernier gros projet de 2026.*

![Le bureau Hydrogen](docs/images/bureau.png)

</div>

---

## C'est quoi ?

Hydrogen démarre en UEFI sur un PC x86-64, prend la main sur la machine et fait tout le reste lui-même : la mémoire, les processus, le disque, le clavier, la souris, l'écran, les fenêtres.

Le noyau, le shell, le gestionnaire de fenêtres et les applications sont tous écrits pour ce projet. Les seules pièces externes sont le chargeur de démarrage Limine, une police 8x8 du domaine public et une photo de la NASA. Tout est listé dans [`docs/THIRD_PARTY.md`](docs/THIRD_PARTY.md).

Le but à long terme : un OS complet, avec son propre langage de programmation en français, qui tourne aussi sur de vieux PC.

## Ce qui marche aujourd'hui

### Il démarre, et il parle français

Au boot, le noyau affiche son logo, lance `init`, puis un shell. Le clavier est en **AZERTY** par défaut.

![Le shell](docs/images/shell.png)

```
hydrogen$ mkdir /data/notes
hydrogen$ write /data/notes/todo.txt bonjour le monde
hydrogen$ cat /data/notes/todo.txt
bonjour le monde
```

Les fichiers écrits dans `/data` vont sur un vrai disque FAT32 et y restent après un redémarrage.

### Un bureau, avec la souris

Tapez `gui` et Hydrogen passe en mode graphique : fond d'écran, barre en bas, fenêtres qu'on déplace, qu'on met au premier plan et qu'on ferme. Ctrl+Alt+Retour arrière (ou « Quitter ») ramène au shell texte.

| Le terminal dans une fenêtre | Dessin |
|---|---|
| ![Terminal](docs/images/terminal.png) | ![Dessin](docs/images/dessin.png) |

Les applications :
- **Terminal** : le shell, dans une fenêtre ;
- **Horloge** : le temps depuis le démarrage ;
- **Dessin** : on dessine à la souris, et « Enregistrer » sauve le dessin sur le disque ;
- **Images** : affiche une image, ici la Terre vue par Apollo 17 ;
- **Éditeur** : pour écrire et lancer des programmes en langage Hydrogen (plus bas) ;
- **DOOM** : oui, DOOM (juste en dessous).

![La Terre vue par Apollo 17 dans le visualiseur](docs/images/terre.png)

### Et il fait tourner DOOM

Le bouton **DOOM** lance le vrai moteur (DoomGeneric) dans une fenêtre du bureau, avec les niveaux libres de [Freedoom](https://freedoom.github.io). Flèches pour bouger, Ctrl pour tirer, Espace pour ouvrir les portes, Échap pour le menu. Et avec le son : les tirs, les portes, les monstres (la musique viendra plus tard).

![DOOM dans Hydrogen](docs/images/doom.png)

Pour y arriver, Hydrogen a appris à sauvegarder les registres de calcul à virgule (FPU/SSE) de chaque programme, et s'est doté de **hylibc**, une petite bibliothèque C maison (`printf`, `malloc`, `fopen`...). Le moteur de DOOM est compilé tel quel, sans une ligne modifiée.

### Il a du son

Hydrogen pilote une carte son **AC'97** (celle de QEMU, et de beaucoup de PC des années 2000) : 48 kHz, 16 bits, stéréo. Tapez `musique` pour entendre « Au clair de la lune ». Avec `make run`, le son sort des haut-parleurs du PC.

Limites :
- pas encore de musique dans DOOM : ses musiques sont des partitions pour un synthétiseur FM qu'il faudrait écrire ;
- un seul programme peut jouer du son à la fois (pas de mélangeur entre programmes) ;
- sans carte AC'97, comme sur les PC plus récents en HD Audio, les programmes restent muets.

### Son propre langage, en français

Hydrogen a son langage de programmation, qui se lit comme l'algorithmique du lycée. On écrit `début`, `si ... alors`, `pour i de 1 à 10 faire`, et la commande `hy` l'exécute directement dans l'OS.

```
algorithme Factorielle

fonction fact(n : entier) : entier
début
    si n <= 1 alors
        retourner 1
    fin si
    retourner n * fact(n - 1)
fin

variables
    i : entier
début
    pour i de 1 à 10 faire
        écrire(i, "! = ", fact(i))
    fin pour
fin
```

![Le langage Hydrogen dans le shell](docs/images/langage.png)

Et on peut écrire ses programmes directement dans Hydrogen, avec l'**Éditeur** du bureau : coloration des mots-clés, numéros de ligne, Ctrl+S pour enregistrer, Ctrl+R pour lancer. La sortie s'affiche en bas, et on peut répondre aux `lire()` du programme.

![L'éditeur](docs/images/editeur.png)

Le guide complet est dans [`docs/langage/`](docs/langage/README.md).

## Sous le capot

| Partie | Ce qu'il y a |
|---|---|
| Démarrage | UEFI, Limine, noyau ELF64 en moitié haute |
| Processeur | GDT, TSS, IDT, APIC local à 100 Hz, I/O APIC via les tables ACPI |
| Mémoire | allocateur de pages, tas noyau, pagination avec NX et pages de garde, un espace d'adressage par processus |
| Processus | ring 3, ordonnanceur à tourniquet, `spawn` / `wait`, zombies et orphelins gérés par `init` |
| Fichiers | initramfs (ustar) sur `/`, FAT32 sur `/data` (noms longs), VFS |
| Matériel | PCI, disque VirtIO, clavier et souris PS/2 |
| Communication | mémoire partagée, canaux de messages, services nommés, `poll` |
| Graphisme | `libgfx` (rendu logiciel, transparence), compositeur en espace utilisateur qui ne redessine que ce qui change |
| Langage | compilateur en une passe vers un bytecode (HVM) et son interpréteur, mêmes sources sur le PC et dans Hydrogen |

Les choix importants sont expliqués dans [`docs/adr/`](docs/adr/), un fichier par décision.

## L'essayer

Il faut l'environnement décrit dans [`docs/BUILDING.md`](docs/BUILDING.md) (clang, lld, QEMU, xorriso).

```sh
make            # construit build/hydrogen.iso
make run        # le lance dans QEMU, avec un disque /data qui reste d'une fois sur l'autre
make test       # tous les tests
```

Sous Windows, `hmake` remplace `make` (depuis PowerShell : `.\hmake.cmd run`).

Dans la fenêtre QEMU : attendez `hydrogen$`, cliquez dedans, tapez `help`, puis `gui`. Si QEMU garde la souris, Ctrl+Alt+G la libère.

## Les tests

Chaque étape a ses tests, et une étape n'est validée que quand ils passent tous. QEMU démarre l'ISO, tape au clavier, bouge la souris, prend des captures d'écran et vérifie les pixels. Le noyau contrôle aussi qu'aucune page mémoire n'est perdue à la fin d'une session.

Le détail de chaque test et les résultats sont dans [`docs/TESTING.md`](docs/TESTING.md).

## La route

| Étape | Sujet | État |
|---|---|---|
| H0 | Outils, ISO reproductible | ✅ |
| H1 | Premier démarrage, console | ✅ |
| H2 | Cœur du noyau : interruptions, mémoire | ✅ |
| H3 | Programmes en ring 3, appels système | ✅ |
| H4 | Disque, fichiers, FAT32 | ✅ |
| H5 | `init`, shell, clavier AZERTY | ✅ |
| H6 | Graphisme, fenêtres, souris | ✅ |
| H7 | **Le langage Hydrogen**, en français façon algorithme | ✅ |
| H8 | **DOOM** : FPU/SSE, bibliothèque C, DoomGeneric et Freedoom | ✅ |
| H9 | Maturité : **son** ✅, réseau, multicœur, compilateur qui se compile lui-même | en cours |

La suite pour H9 : il reste le réseau, le multicœur et le compilateur qui se compile lui-même. La musique de DOOM ou le démarrage en BIOS pour les vieux PC (issue #6) sont aussi possibles. Prochaine étape prévue : le réseau, avec une carte virtio-net puis une petite pile IP, jusqu'à répondre à un `ping`.

Le plan complet est dans [`docs/ROADMAP.md`](docs/ROADMAP.md). Plus tard : démarrer aussi en BIOS sur de vieilles machines (issue #6).

## Organisation du dépôt

```
kernel/    le noyau (C17 + assembleur x86-64)
lang/      le langage Hydrogen : compilateur et machine virtuelle
user/      les programmes : init, sh, gui, term, paint, viewer, hy, edit, doom...
           et hylibc, la petite bibliothèque C (user/libc)
third_party/  le code venu d'ailleurs, tel quel (DoomGeneric, stb_image...)
tools/     scripts de build et de test, outils pour le PC hôte
tests/     tests unitaires exécutés sur le PC hôte
assets/    images d'origine (licences dans docs/THIRD_PARTY.md)
docs/      architecture, décisions (ADR), tests, feuille de route
```

## Licence

Hydrogen est un logiciel libre sous **GPL-3.0-or-later** (voir [`LICENSE`](LICENSE)) : vous pouvez l'utiliser, l'étudier, le modifier et le redistribuer, à condition de publier vos modifications sous la même licence.

Les composants externes gardent leur propre licence (Limine en BSD, la police 8x8 et la photo d'Apollo 17 dans le domaine public, stb_image en domaine public ou MIT, DoomGeneric en GPL-2.0 ou ultérieure, les données Freedoom en BSD-3-Clause), listées dans [`docs/THIRD_PARTY.md`](docs/THIRD_PARTY.md).

---

<div align="center">
<sub>Hydrogen · 2026 · fait avec patience, café et beaucoup de <code>triple fault</code></sub>
</div>
