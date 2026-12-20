# SilkyOS Compagnon (Android)

Petite app qui apporte à SilkyOS, en Bluetooth, ce qu'il ne peut pas obtenir sans WiFi :
l'heure et la météo. Aucun service tiers : la météo vient d'Open-Meteo (comme en WiFi),
téléchargée par le téléphone puis transmise à la montre.

## Ce qu'elle fait

- **Associer** : cherche les SilkyOS à portée (filtrés sur l'UUID du service) et retient l'adresse.
- **Synchro** (à l'ouverture, au bouton, et toutes les 30 min en arrière-plan via WorkManager) :
  1. connexion, envoi de l'heure UTC ;
  2. `bonjour` → SilkyOS répond `info` (version, batterie, villes avec coordonnées) ;
  3. météo d'Open-Meteo pour **les villes de SilkyOS** (une seule requête), ou pour la
     **position du téléphone** si SilkyOS n'a aucune ville (elle est alors ajoutée à sa liste) ;
  4. envoi d'un message `meteo` par ville, puis déconnexion.

En arrière-plan, Android donne rarement une position fraîche : l'app réutilise la dernière
position obtenue quand elle était ouverte.

## Protocole

Service `c376a333-7d4f-4a0b-b71c-5c2c3be779ad`
- RX `daa9c59c-9171-49a3-b25b-0aee044b351c` : téléphone → SilkyOS (écriture)
- TX `fb68d424-9b93-434e-9331-c0d9072fe72f` : SilkyOS → téléphone (notifications)

Une ligne de JSON par message, terminée par `\n`, découpée selon le MTU.

| Sens | Message |
|---|---|
| → | `{"t":"bonjour"}` |
| → | `{"t":"heure","ts":1766236800}` (UTC) |
| → | `{"t":"meteo","ville":"Paris","lat":48.85,"lon":2.35,"temp":12,"hum":80,"vent":15,"code":3,"uv":2,"j":[[min,max,code,pluie]×3]}` (codes WMO) |
| ← | `{"t":"info","fw":"0.3","build":3,"bat":87,"chg":0,"villes":[["Paris",48.85,2.35]]}` |

La référence côté firmware est en tête de `src/Bluetooth.cpp` : les deux doivent rester identiques.

## Compiler et installer

Avec le JDK d'Android Studio :

```sh
export JAVA_HOME=/opt/android-studio/jbr
./gradlew assembleRelease          # app/build/outputs/apk/release/app-release.apk (~2 Mo)
adb install -r app/build/outputs/apk/release/app-release.apk
```

La version release est signée avec la clé de debug : parfait pour un usage perso.
Il faut Android 13 ou plus.
