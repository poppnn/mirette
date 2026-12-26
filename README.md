# Mirette

Tableau de bord de voiture avec des yeux, pour l'écran tactile JC3248W535 (3,5 pouces, ESP32-S3, 480×320).

**Installer depuis le navigateur** (Chrome ou Edge) : https://poppnn.github.io/mirette/

![Page musique](docs/img/1_musique.png)

Les pages tournent en boucle par glissement vertical. Spectre, Décibels, Compagnon et LED peuvent être masquées.

1. **Musique** : titre, artiste, progression, pause, piste, volume. Télécommande l'iPhone en Bluetooth LE, le son ne passe pas par l'écran.
2. **Spectre** : 20 bandes en direct du micro, ou une animation simulée sans micro.
3. **Décibels** : niveau et maximum, avec un micro.
4. **Compagnon** : deux yeux animés, qui dansent, boudent, bâillent et portent des tenues. Le lien grandit avec la musique et les caresses, et se garde d'un trajet à l'autre.

   ![Compagnon](docs/img/compagnon.gif)

5. **LED** : barre Govee H7090 (option). Reliée en permanence, elle reprend son dernier réglage au démarrage.
6. **Réglages** : style, écran, iPhone, options. Tous les réglages sont dans la table `SETTINGS` (`src/settings.h`), qui construit aussi la page web.
7. **Système** : infos, page web, mise à jour sans fil, oubli de l'iPhone (à oublier aussi dans ses réglages Bluetooth).

L'heure, les appels et les notifications viennent de l'iPhone et s'affichent par-dessus toutes les pages.

La page web et la mise à jour redémarrent l'écran sans Bluetooth, le temps de la session. L'écran crée alors le Wi-Fi « Mirette », avec un mot de passe tiré au sort. La mise à jour passe par le partage de connexion de l'iPhone et vérifie le certificat de GitHub (`src/ota_roots.h`). La nouvelle version n'est gardée qu'au premier toucher de l'écran, sinon la précédente revient au démarrage suivant.

## Micro (option)

Sans micro, l'écran ne connaît que le titre et la lecture : l'iPhone n'envoie pas le son en Bluetooth LE. Avec un INMP441, tout suit le vrai son. L'activer dans Réglages > Options > Micro.

| INMP441 | JC3248W535 |
|---|---|
| SCK | GPIO 15 |
| WS | GPIO 16 |
| SD | GPIO 7 |
| L/R, GND | GND |
| VDD | 3,3 V |

## Développer

| Commande | Effet |
|---|---|
| `pio run -t upload` | compile et flashe l'écran |
| `pio run -e sim` puis `.pio/build/sim/program` | teste l'interface sur PC et écrit des captures dans `sim/out/` (dossier à créer) |
| `pio run -e iphone` puis `.pio/build/iphone/program` | rejoue les appels et notifications d'un faux iPhone |

Affichage : le cœur 1 dessine dans une image en PSRAM pendant que le cœur 0 envoie la précédente par DMA (`src/board_jc3248.cpp`). La page Système montre les images par seconde du dernier glissement et des yeux.

Chaque push sur `main` lance les tests, compile et publie le web flasher.

Les titres peuvent être en alphabet latin, grec, cyrillique ou en japonais. Un caractère absent (emoji, arabe, coréen...) n'est pas affiché.

Les polices de `src/fonts/` viennent de Manrope, Source Han Sans (japonais) et Font Awesome 5 (icônes), avec leurs licences à côté. Elles sont converties avec `lv_font_conv` ; la commande exacte est en tête de chaque fichier.
