> **Vice Rewind** est une adaptation de Tenet-VI par jon2281. Le guide ci-dessous décrit la version originale de Wilnox23. Pour Vice Rewind, consultez le [guide de cette version](README.md) et les [crédits](CREDITS.md).

# Tenet-VI : remonter le temps dans GTA VI

[English](./README.md) | **Français**

Maintiens un bouton et tout le monde du jeu repart en arrière, en direct, jusqu'à **15 secondes** : toi, les passants, la circulation, les explosions, le son, la police. Ce n'est pas une vidéo : tu peux regarder autour de toi pendant le retour, et tu reprends la partie là où tu relâches. Le mod tient en un fichier, `Rewind.asi`.

Version actuelle : **v0.8.7** (encore en test). Toutes les versions sont dans le [journal](./CHANGELOG.fr.md).

> Mode histoire hors ligne uniquement.

## Ce qu'il te faut

- Grand Theft Auto VI, version Xbox Series `1.0.2.1`, lancé avec VODKA (testé avec la 0.9.2)
- [ViceHook](https://github.com/0x000NULL/vicehook/releases) `0.31.0` ou plus récent

## Installation

1. Fais une copie de tes sauvegardes.
2. Lance le jeu une fois avec VODKA, puis ferme-le.
3. Dézippe ViceHook et lance son `install.bat`.
4. Télécharge `Rewind-v0.8.7.zip` sur la [page Releases](https://github.com/Wilnox23/Tenet-VI/releases) et dézippe-le.
5. Copie seulement `Rewind.asi` dans le dossier `mods` de VODKA, à côté de `ViceHook.dll`.
6. Lance le jeu.

Pour désinstaller, supprime `Rewind.asi` du dossier `mods`.

## Commandes

| Action | Manette Xbox | Clavier |
|---|---|---|
| Rembobiner (maintenir) | **LB + RB**, appuyés ensemble | **Page Down** |

Relâche pour reprendre la partie à cet instant.

## Ce qui revient en arrière

| | État |
|---|---|
| Toi, les passants et les véhicules : places, vitesses, animations, habits, roues | Fonctionne |
| Morts, chutes, blessures, véhicules abîmés | Fonctionne |
| Voitures déjà supprimées par le jeu : recréées, avec leur conducteur | Fonctionne, quelques-unes se perdent |
| Explosions, feu, fumée, brûlures, marques au sol | Fonctionne |
| Grenades, bombes collantes, roquettes, balles et munitions | Fonctionne |
| Objets cassés ou déplacés (panneaux, poteaux, grillages) | Fonctionne |
| Police : étoiles et ce qu'elle sait de toi | Fonctionne |
| Son, joué à l'envers | Fonctionne |
| Trains, motos et vélos, parachutes | Codé, pas assez vérifié |
| Profil criminel et relation | Ne marche pas encore |
| Rembobiner après ta mort | Pas fait |

## Problèmes connus

- **Les autres mods qui touchent aux animations** (Kerosene, par exemple) utilisent le même endroit du jeu. Le retour se fait alors sans animations : les gens glissent. Retire l'autre mod pour les retrouver. `ViceHook.log` indique `Bones OFF` dans ce cas.
- Les FPS baissent pendant un retour, surtout après avoir roulé vite.
- Le jeu a planté quelques fois pendant les tests, sans cause prouvée.

En cas de plantage, ouvre une « issue » avec `mods/ViceHook.log` et `mods/ViceHook-crash.txt`, copiés **avant** de relancer le jeu. Enlèves-en d'abord ton nom d'utilisateur Windows : les chemins peuvent le contenir.

## Effet visuel

`Rewind-effet.txt` est créé à côté de `Rewind.asi` la première fois, et relu à chaque retour (les clés françaises et anglaises sont toutes les deux acceptées) :

| Réglage | Ce qu'il change | Valeurs |
|---|---|---|
| `effet` | l'effet | `sandevistan`, `basique`, `aucun` |
| `style` | les couleurs | `edgerunners`, `rouge`, `rgb` (arc-en-ciel) |
| `force_fond` | la force de la teinte du décor | `0` à `100` |
| `nombre_copies` | les copies laissées derrière | `0` à `16` |
| `ecart` | la distance entre deux copies, en mètres | ex. `0.45` |
| `duree` | les secondes avant qu'une copie disparaisse | ex. `1.6` |
| `fond`, `copie_debut`, `copie_milieu`, `copie_fin` | tes propres couleurs | `RRVVBB` |

## Le compiler soi-même

Visual Studio 2022 (MSVC x64) et CMake 3.21 ou plus récent :

```bash
cmake -B build -A x64
cmake --build build --config Release -- -m
ctest --test-dir build -C Release --output-on-failure
```

Ou `./b.sh` dans Git Bash, qui fait les trois. Le résultat est `build/Release/Rewind.asi`. Sur GitHub, **Actions > Build > Run workflow** prépare un zip prêt à installer. Le rôle de chaque fichier est décrit dans le [README anglais](https://github.com/Wilnox23/Tenet-VI/blob/v0.8.7/README.md#build-it-yourself).

## Licence et crédits

- Tenet-VI est sous **GNU GPL-3.0** ([LICENSE](./LICENSE)).
- **SDK ViceHook** (`SDK/`) : MIT, © 2026 Ethan Aldrich ([licence](./SDK/LICENSE-vicehook)).
- **GTA VI NativeDB** (`SDK/inc/natives.h`), issu de ScriptHook VI : CC BY 4.0 ([licence](./SDK/LICENSE-nativedb)).
- **Kerosene** (MIT) : disposition des dossiers de police (`src/police.cpp`, recherches de Gamen0ut) et façon d'enfiler les vêtements (`src/clothes.cpp`, recherches de nvianin et arcalone) ([licence](./licenses/Kerosene-MIT.txt)).

Sans lien avec Rockstar Games ni Take-Two Interactive.
