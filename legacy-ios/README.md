# Nuvio Legacy pour iPad

Prototype natif indépendant de l’interface Compose, destiné à l’iPad Air de première génération. Il utilise UIKit et AVPlayer, et cible iOS 12.0 sur arm64.

## Essayer sur l’iPad

1. Dans l’onglet **Actions** du fork, ouvrir la dernière exécution réussie de **Nuvio Legacy iOS 12** et télécharger l’artefact.
2. Extraire `NuvioLegacy-unsigned.ipa` du ZIP. L’IPA doit être signée avant installation.
3. Sur Windows, connecter l’iPad par USB et utiliser un outil de signature qui prend en charge iOS 12, par exemple [Sideloadly](https://sideloadly.io/faq.html). Sélectionner l’iPad et le fichier IPA dans cet outil.
4. Depuis **Paramètres**, ouvrir un lien vidéo HTTPS direct ou toucher **+** pour ajouter l’adresse `manifest.json` HTTPS d’une extension Stremio. Depuis **Accueil** ou **Rechercher**, toucher une affiche puis choisir les sources du film ou de l’épisode.

## Fonctionnalités

- Catalogues de films fournis par les extensions ajoutées et lecture de leurs liens HTTPS directs.
- Ouverture manuelle de liens HTTPS MP4 ou HLS. Les formats et codecs dépendent d’AVPlayer et de l’iPad.
- Téléchargement au premier plan des fichiers MP4 proposés par une source directe. Les vidéos téléchargées sont accessibles hors connexion dans **Paramètres → Téléchargements**.
- Consultation de l’historique Nuvio Cloud du profil, avec ajout des lectures terminées sur l’iPad.
- Liste de suivi Trakt en lecture. Dans **Paramètres → Trakt**, renseigner l’identifiant public d’une [application de développement Trakt](https://developer.trakt.tv/docs/create-an-app) utilisable par le compte. L’adresse de retour est `org.nuviolegacy.player://trakt/callback`. Une fois associée, la liste est accessible dans **Bibliothèque**. Nuvio Legacy utilise l’API Trakt et n’est ni approuvé ni certifié par Trakt.
- Pour associer Trakt depuis un navigateur récent, choisir **Code sur un autre appareil** et saisir le code temporaire sur le site indiqué. Le Client ID est celui de l’application Trakt, distinct du code temporaire.
- Les fichiers de sous-titres SRT et WebVTT fournis par une source compatible ou par une extension locale ou Cloud sont proposés par **Choisir les sous-titres** avant la lecture.
- Dans **Paramètres → Extensions et plugins Cloud**, il est possible d’autoriser un dépôt de plugins pour le profil sélectionné. Choisir ensuite **Chercher avec les plugins** dans l’écran des sources d’un titre identifié par TMDB. Le moteur QuickJS prend en charge les plugins `getStreams` compatibles, avec `fetch` en GET HTTPS vers l’origine du dépôt. Les plugins demandant des modules supplémentaires, des en-têtes personnalisés ou d’autres origines peuvent rester incompatibles.
- Accueil et recherche de films et séries via Cinemeta et les extensions compatibles. Les résultats, la bibliothèque et les saisons ont leurs propres écrans. Les recherches récentes et les favoris locaux restent sur l’iPad.
- L’association d’appareil et la lecture de la bibliothèque Cloud utilisent la clé cliente publique du serveur officiel, publiée par [Nuvio](https://github.com/NuvioMedia/self-host/blob/main/.env.example). La variable de compilation facultative `NUVIO_PUBLISHABLE_KEY` peut remplacer cette valeur. Les jetons de session sont conservés dans le trousseau de l’iPad.
- Les adresses d’extensions sont enregistrées localement. Cinemeta fournit des métadonnées. Les liens de lecture proviennent des extensions ajoutées.

Le choix d’un profil Cloud charge sa bibliothèque, ses extensions actives et sa progression récente. La bibliothèque retrouve le dernier profil choisi si celui-ci demeure sans code. Une fois le profil sélectionné, une fiche permet d’enregistrer un titre dans le Cloud et le lecteur envoie la progression de lecture à Nuvio. Les positions restent également enregistrées sur l’iPad. Le lecteur accepte les sources HTTPS directes compatibles avec AVPlayer sur l’iPad.

## Compilation

Le workflow utilise un runner GitHub macOS et cible explicitement `arm64-apple-ios12.0` avec Clang. Il vérifie la version minimale inscrite dans le binaire et dans le plist avant d’empaqueter l’IPA. Ce contrôle ne remplace pas un essai sur iPad.

Sur macOS avec Xcode 16.4, la même compilation se lance avec `bash legacy-ios/build.sh`.

Le code de ce prototype est sous GPL-3.0, comme le dépôt dont il est dérivé.
