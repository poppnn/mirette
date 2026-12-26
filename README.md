# Mirette

Tableau de bord de voiture avec des yeux, pour deux écrans tactiles :

- **JC3248W535** : 3,5 pouces, ESP32-S3, 480×320, capacitif (`env:ecran`)
- **CYD ESP32-2432S028** : 2,8 pouces, ESP32, 320×240, résistif (`env:cyd`). Couleurs en négatif : appuyer une fois sur BOOT.

**Installer depuis le navigateur** (Chrome ou Edge) : https://poppnn.github.io/car-dashboard-s3/

![Page musique](docs/img/1_musique.png)

Six pages en boucle, par glissement vertical :

1. **Musique** : titre, artiste, pause, piste, volume. Télécommande l'iPhone en Bluetooth LE (Apple Media Service), le son ne passe pas par l'écran.
2. **Spectre** : 20 bandes en direct du micro, ou une animation simulée sans micro.
3. **Décibels** : niveau et maximum, avec un micro.
4. **Compagnon** : deux yeux, trois styles. Content quand on le touche, boude si on insiste, danse avec la musique, s'endort au calme, sursaute à un bruit soudain (avec un micro). L'intérieur des yeux s'anime : reflets, barres de son, ondes, cœurs, spirales.

   ![Compagnon](docs/img/compagnon.gif)

5. **Réglages** : couleur (les 6 accents du M5Dial Music), style des yeux, luminosité, micro.
6. **Système** : état de l'iPhone, température, mémoire, version, oubli de l'iPhone (à oublier aussi dans les réglages Bluetooth de l'iPhone).

## Micro (option)

Sans micro, l'écran ne connaît que le titre et la lecture : l'iPhone n'envoie pas le son en Bluetooth LE. Avec un INMP441, tout suit le vrai son. L'activer dans Réglages > Micro.

| INMP441 | CYD | JC3248W535 |
|---|---|---|
| SCK | GPIO 22 | GPIO 15 |
| WS | GPIO 27 | GPIO 16 |
| SD | GPIO 35 | GPIO 7 |
| L/R, GND | GND | GND |
| VDD | 3,3 V | 3,3 V |

## Développer

| Commande | Effet |
|---|---|
| `pio run -e ecran -t upload` ou `-e cyd` | compile et flashe l'écran |
| `pio run -e sim` puis `.pio/build/sim/program` | teste l'interface sur PC et écrit des captures dans `sim/out/` (dossier à créer) ; `sim_cyd` et `sim/out_cyd/` pour le CYD |

Chaque push sur `main` lance les tests, compile et publie le web flasher.

Les titres peuvent être en alphabet latin, grec, cyrillique ou en japonais. Un caractère absent (emoji, arabe, coréen...) n'est pas affiché.

Les polices de `src/fonts/` viennent de Manrope, Source Han Sans (japonais) et Font Awesome 5 (icônes), avec leurs licences à côté. Elles sont converties avec `lv_font_conv` ; la commande exacte est en tête de chaque fichier.
