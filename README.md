# Tableau de bord

Tableau de bord de voiture pour l'écran tactile JC3248W535 (ESP32-S3, 480×320).

**Installer depuis le navigateur** (Chrome ou Edge) : https://poppnn.github.io/car-dashboard-s3/

![Page musique](docs/img/1_musique.png)

Cinq pages en boucle, par glissement vertical :

1. **Musique** : titre, artiste, pause, piste, volume. Télécommande l'iPhone en Bluetooth LE (Apple Media Service), le son ne passe pas par l'écran.
2. **Spectre** : animation simulée tant qu'il n'y a pas de micro.
3. **Décibels** : prête, renvoie « Micro non branché » tant que `mic_db()` (`src/main.cpp`) n'est pas écrite.
4. **Compagnon** : deux yeux qui clignent, regardent autour d'eux et sourient au toucher.
5. **Paramètres** : luminosité, oubli de l'iPhone, infos système.

## Développer

| Commande | Effet |
|---|---|
| `pio run -t upload` | compile et flashe l'écran |
| `pio run -e sim` puis `.pio/build/sim/program` | teste l'interface sur PC et écrit des captures dans `sim/out/` (dossier à créer) |

Chaque push sur `main` lance les tests, compile et publie le web flasher.

Les polices de `src/fonts/` viennent de Montserrat (licence OFL), converties avec `lv_font_conv --no-compress --bpp 4 --format lvgl`.
