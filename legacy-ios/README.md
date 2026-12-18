# Nuvio Legacy pour iPad

Prototype natif indépendant de l’interface Compose, destiné à l’iPad Air de première génération. Il utilise UIKit et AVPlayer, et cible iOS 12.0 sur arm64.

## Essayer sur l’iPad

1. Dans l’onglet **Actions** du fork, ouvrir la dernière exécution réussie de **Nuvio Legacy iOS 12** et télécharger l’artefact.
2. Extraire `NuvioLegacy-unsigned.ipa` du ZIP. L’IPA doit être signée avant installation.
3. Sur Windows, connecter l’iPad par USB et utiliser un outil de signature qui prend en charge iOS 12, par exemple [Sideloadly](https://sideloadly.io/faq.html). Sélectionner l’iPad et le fichier IPA dans cet outil.
4. Dans l’app, ouvrir un lien vidéo HTTPS direct ou toucher **+** pour ajouter l’adresse `manifest.json` HTTPS d’une extension Stremio. Pour un premier essai, utiliser un flux HLS ou un MP4 H.264/AAC que l’on peut déjà ouvrir dans Safari.

## Fonctionnalités

- Catalogues de films fournis par les extensions ajoutées et lecture de leurs liens HTTPS directs.
- Ouverture manuelle de liens HTTPS MP4 ou HLS. Les formats et codecs dépendent d’AVPlayer et de l’iPad.
- Les adresses d’extensions sont enregistrées localement. L’app ne fournit aucune vidéo ni extension préinstallée.

Les séries, catalogues avec paramètres obligatoires, torrents, formats nécessitant un lecteur externe, liens demandant des en-têtes HTTP personnalisés et la synchronisation du compte Nuvio sont hors du périmètre du prototype.

## Compilation

Le workflow utilise un runner GitHub macOS et cible explicitement `arm64-apple-ios12.0` avec Clang. Il vérifie la version minimale inscrite dans le binaire et dans le plist avant d’empaqueter l’IPA. Ce contrôle ne remplace pas un essai sur iPad.

Sur macOS avec Xcode 16.4, la même compilation se lance avec `bash legacy-ios/build.sh`.

Le code de ce prototype est sous GPL-3.0, comme le dépôt dont il est dérivé.
