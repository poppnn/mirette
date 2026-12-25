# Tableau de bord

Tableau de bord de voiture pour deux écrans tactiles :

- **JC3248W535** : 3,5 pouces, ESP32-S3, 480×320, capacitif (`env:ecran`)
- **CYD ESP32-2432S028** : 2,8 pouces, ESP32, 320×240, résistif (`env:cyd`). Couleurs en négatif : appuyer une fois sur BOOT.

**Installer depuis le navigateur** (Chrome ou Edge) : https://poppnn.github.io/car-dashboard-s3/

![Page musique](docs/img/1_musique.png)

Six pages en boucle, par glissement vertical :

1. **Musique** : titre, artiste, pause, piste, volume. Télécommande l'iPhone en Bluetooth LE (Apple Media Service), le son ne passe pas par l'écran.
2. **Spectre** : animation simulée tant qu'il n'y a pas de micro.
3. **Décibels** : prête, renvoie « Micro non branché » tant que `mic_db()` (`src/main.cpp`) n'est pas écrite.
4. **Compagnon** : deux yeux, trois styles. Content quand on le touche, boude si on insiste, danse avec la musique, s'endort au calme, sursaute au bruit (avec un micro).

   ![Compagnon](docs/img/compagnon.gif)

5. **Réglages** : couleur (les 6 accents du M5Dial Music), style des yeux, luminosité.
6. **Système** : état de l'iPhone, température, mémoire, version, oubli de l'iPhone (à oublier aussi dans les réglages Bluetooth de l'iPhone).

## Développer

| Commande | Effet |
|---|---|
| `pio run -e ecran -t upload` ou `-e cyd` | compile et flashe l'écran |
| `pio run -e sim` puis `.pio/build/sim/program` | teste l'interface sur PC et écrit des captures dans `sim/out/` (dossier à créer) ; `sim_cyd` et `sim/out_cyd/` pour le CYD |

Chaque push sur `main` lance les tests, compile et publie le web flasher.

Les titres peuvent être en alphabet latin, grec, cyrillique ou en japonais. Un caractère absent (emoji, arabe, coréen...) n'est pas affiché.

Les polices de `src/fonts/` viennent de Manrope, Source Han Sans (japonais) et Font Awesome 5 (icônes), avec leurs licences à côté. Elles sont converties avec `lv_font_conv` ; la commande exacte est en tête de chaque fichier.
