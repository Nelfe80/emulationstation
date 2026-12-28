# Contrat d’intégration optionnelle entre APIExpose et EmulationStation

**Proposition v1 pour APIExpose.** Les commandes natives décrites ici existent sur le fork expérimental d’EmulationStation (ES). Leur adoption par RetroBat reste à décider. Une installation existante d’APIExpose doit continuer à démarrer, recevoir des invitations et afficher ses panneaux avec sa version habituelle d’ES. Le déploiement de ce fork et l’activation de son API sont facultatifs. Le splash de démarrage est hors du périmètre de l’intégration. Une scène avant une partie s’ouvre à la demande d’APIExpose, après sélection du jeu.

## Choix du mode pour une installation

Pour la première intégration, garder le comportement actuel par défaut. Une option explicite d’APIExpose pourra autoriser l’essai des fonctions natives et permettre leur désactivation. Cette option fait partie du travail futur côté APIExpose. Elle ne doit ni remplacer le binaire ES, ni modifier les réglages de l’utilisateur. Le réglage ES `ExternalFrontendApi` est lui aussi désactivé par défaut.

| Situation au début de l’action | Comportement attendu d’APIExpose |
| --- | --- |
| Configuration existante ou essai désactivé | Utiliser le pilotage et les panneaux actuels. Le démarrage et l’acceptation d’une invitation fonctionnent indépendamment du fork. |
| Essai autorisé, ES ancien, serveur absent, sonde inaccessible, réponse illisible ou capacité incompatible | Garder le parcours existant pour les fonctions concernées. Une sonde à délai court peut se faire en arrière-plan. L’indisponibilité de la sonde ne bloque pas le service. |
| Navigation v1 et journal v2 disponibles, fonctions de panneau incomplètes | Une demande explicite de navigation peut utiliser ES. Une invitation qui nécessite le volet interactif conserve le parcours APIExpose complet. |
| Toutes les capacités requises sont présentes, ES est au premier plan et l’interaction peut être prise en charge | Employer le parcours natif pour cette interaction. Un seul panneau reçoit les entrées du joueur. |
| Redémarrage d’ES, nouvelle connexion, changement d’instance ou désactivation | Invalider les capacités et les identifiants de l’ancienne instance. Négocier de nouveau pour les prochaines actions. Une opération déjà envoyée suit les règles de reprise ci-dessous. |

Lire localement `GET http://127.0.0.1:1234/caps`. Exiger HTTP 200 avec un objet JSON. Ignorer les propriétés supplémentaires. Une valeur de type inattendu ou une version dont la compatibilité est inconnue désactive uniquement l’usage concerné. Le numéro de version général d’ES et le résultat actuel de la sonde de disponibilité d’APIExpose ne suffisent pas à négocier ces fonctions. Aujourd’hui, cette sonde renvoie vrai dès qu’elle reçoit une réponse HTTP. [Sonde actuelle dans APIExpose][sonde]

| Usage | Valeurs publiées par ce fork et comprises par le contrat v1 |
| --- | --- |
| Navigation directe avec confirmation | Entiers `FrontendNavigation: 1` et `Events: 2`, puis lecture effective de `GET /events`. |
| Invitation avec volet latéral, listes ou onglets et actions à la manette | Capacités de navigation ci-dessus, entier `NativePanels: 3` et booléens `DockedPanel: true`, `DynamicComponentTree: true`, `InputActionMap: true`. |
| Actualisation de la présentation d’un jeu, si utilisée | Booléen `RefreshGamePresentation: true` et journal compatible pour suivre la commande. Cette capacité est indépendante de la navigation. |
| Police de menu du thème sur les textes d’une scène ou d’un overlay | Booléen `PresentationMenuFonts: true`, en plus de la capacité de la surface. Envoyer `fontRole` avec `title` ou `body`. Si la capacité manque, omettre ce champ et garder la même présentation. |
| Notification, badge ou progression pendant la navigation | Entiers `PresentationOverlay: 1` et `Events: 2`. Un overlay laisse les entrées à la vue active. |
| Scène avant une partie, choix du joueur, libération du lancement ou résultats et revanche | Entiers `PresentationScene: 1` et `Events: 2`. Le client doit pouvoir identifier le jeu sélectionné. Une scène de résultats exige aussi la session ES restaurée. |
| Session NelfePlay avec profil imposé, sur Windows | Entiers `LaunchSession: 1` et `Events: 2`, sélection prête et emulatorLauncher compatible installé à côté d’ES. |
| Données sociales et visibilité intégrées dans le thème | Entiers `ThemeDataBindings: 1` et `Events: 2`. Le thème déclare les clés qu’il affiche. |

Les routes natives sont destinées au service local. Le service dialogue avec ES sur la boucle locale IPv4. Les clients distants continuent d’utiliser les routes publiques d’APIExpose.

Pour une demande avec plusieurs réponses, APIExpose fournit une modale générique et associe chaque identifiant de choix à sa propre action. Le fork expose également les compositions libres, les écrans de résultats et les valeurs dynamiques d’un thème. Le lancement depuis une scène utilise la commande du système configuré dans ES. Les modes qui nécessitent un cœur, un replay ou des options réseau spécifiques conservent leur parcours tant qu’une capacité compatible ne prend pas en charge ces paramètres. [Protocole de présentation et exemples de choix](presentation.md) · [Périmètre d’emulatorLauncher et évolutions envisagées](lancement-retrobat.md)

## Lancement d’une session NelfePlay sur Windows

Sur une installation qui autorise cette intégration, APIExpose vérifie le profil, le binaire du lanceur et les capacités avant de choisir son parcours. Avec ES classique, l’option désactivée ou une dépendance incompatible, il utilise son lancement existant. La libération d’une scène v1 garde sa commande habituelle. Le client peut traiter un jeu local déjà sélectionné directement dans sa liste d’origine ou dans une collection.

Lire l’epoch et la sélection stable de `GET /events`. APIExpose prépare un manifeste à usage unique dans `%LOCALAPPDATA%\RetroBat\launch-sessions\<sessionId>.json` puis envoie une seule requête `POST /launch-session` sur la boucle locale. Exemple pour un jeu sélectionné dans les favoris.

```json
{"sessionId":"a37596bc00794174b820238343788b9e","epoch":"17967177403990000","system":"snes","path":"D:/RetroBat/roms/snes/Europe/Exemple.zip"}
```

Les quatre champs sont des chaînes obligatoires. L’identifiant compte 32 chiffres hexadécimaux minuscules. L’epoch est la chaîne opaque du processus ES, `system` est le système d’origine et `path` le chemin du catalogue avec sa casse. Le corps UTF-8 est limité à 16 Kio. ES rejette les champs inconnus, en double ou de type inattendu. Les paramètres métier (cœur, rôle, ports et données de connexion) sont échangés entre APIExpose et emulatorLauncher.

HTTP 202 renvoie `requestId`. Le journal donne ensuite `command-result [requestId, "launch-session", sessionId, erreur]`. Une erreur vide signifie qu’ES a accepté la transition. Sur le fil d’interface, ES vérifie l’epoch, la sélection stabilisée, l’unicité de la demande et la commande configurée. Les erreurs comprennent `epoch-changed`, `session-consumed`, `frontend-not-ready`, `selection-changed`, `unsupported-game`, `launcher-unavailable` et `expired`. Les vérifications ES du jeu (y compris les éventuelles confirmations de BIOS et de format) s’appliquent encore. Le même identifiant accepté est consommé jusqu’au redémarrage d’ES.

ES vérifie que la commande du système appelle le fichier `emulatorLauncher.exe` adjacent à son propre exécutable et que son SHA-256 correspond au fichier voisin `emulatorLauncher.session-v1.sha256`. Juste avant le départ, ES contrôle de nouveau la commande développée et garde le lanceur vérifié ouvert pendant l’exécution. Une modification incompatible déclenche `launch-session-rejected [sessionId, "launcher-unavailable"]`. ES transmet la ROM, les options de la commande du système et les mappings habituels, auxquels il ajoute `-launchsession <sessionId>`. Le manifeste détermine le rôle réseau pour cette partie, y compris quand la création automatique de lobby ES est activée.

Pour cette demande, `game-launching [path, system, title, sessionId]` associe l’identifiant client à la séquence ES de lancement. Les événements de processus et de restauration existants gardent cette dernière séquence. La confirmation du lanceur (`<sessionId>.started.json` et son `launcherPid`) permet au client d’identifier le processus. APIExpose reste responsable du suivi des pairs, des sièges et des résultats. Après un envoi ambigu ou accepté, une reprise doit observer le journal et le reçu. Lancer une seconde commande pourrait doubler le démarrage.

## Navigation et identité du jeu

| Intention | Corps de `POST /navigate` sur ES |
| --- | --- |
| Montrer le système dans le carrousel | `{"system":"snes"}` |
| Entrer dans sa liste sans imposer un jeu | `{"system":"snes","view":"gamelist"}` |
| Sélectionner une ROM dans son système | `{"system":"snes","path":"./Europe/Exemple.zip"}` |
| Sélectionner cette ROM dans les favoris | `{"system":"snes","collection":"favorites","path":"./Europe/Exemple.zip"}` |

`system` désigne le système ES d’origine et `collection` le nom interne de la collection affichée. Le chemin désigne l’entrée du catalogue local, en valeur absolue fournie par ES ou relative à la racine ROM du système. Fournir l’orthographe et la casse du catalogue. Pour un jeu installé sous forme de dossier `.game`, utiliser le chemin de l’entrée ES, qui peut différer du fichier lu par l’émulateur. Un titre affiché, un identifiant distant de salle ou un nom générique de plateforme ne permettent pas d’identifier seuls la ROM. Le carrousel exige une tuile visible propre au système. La liste d’un système regroupé peut s’ouvrir dans son dossier visible sur la tuile parente.

Le corps est un objet JSON UTF-8 de 64 Kio maximum. Pour v1, envoyer uniquement les champs reconnus. Les limites de longueur ci-dessous portent sur les octets UTF-8.

| Champ | Type et règle |
| --- | --- |
| `system` | Chaîne obligatoire et non vide, 160 octets maximum. |
| `view` | Facultatif. `system` pour le carrousel, `gamelist` pour la liste. Sans `view`, la présence de `path` choisit la liste, son absence choisit le carrousel. |
| `path`, `collection` | Chaînes facultatives et non vides si présentes, respectivement 8 192 et 160 octets maximum. `collection` exige `path`. Le carrousel exclut `path`. |
| `fromPanel` | Facultatif. Objet contenant `id` (identifiant de panneau ES) et `instance` (entier positif, séquence du panneau dans l’epoch courant). |
| `panel` | Facultatif. Définition acceptée par `POST /panel`. Laisser ES renseigner `selectionSequence` et `gameMenuInstance`. |
| `openGameMenu` | Booléen facultatif, faux par défaut. La valeur vraie requiert `path` et un `panel` ancré. |

Les routes publiques existantes `POST /api/v1/es/controller/goto-system` et `goto-game` gardent leurs paramètres et leur réponse `EsControllerActionResult`. Traduire `Enter=false` en carrousel et `Enter=true` en liste. Pour `GamePath`, utiliser le chemin résolu dans le système demandé. Si le client fournit seulement `GameName`, le mode natif exige une correspondance unique avant envoi. Préserver la navigation existante par nom en mode classique et traiter explicitement une ambiguïté dans le nouveau mode. Pour une collection demandée explicitement, signaler son indisponibilité si le parcours actif ne permet pas de garantir cette vue. Conserver la désactivation du module, le mode simulation, l’annulation et la forme des réponses. Garder les statuts publics existants, en particulier 200 pour une opération réussie, 400 pour les entrées invalides déjà reconnues, 404 pour une cible absente et 409 pour les conflits d’état et de vérification. En simulation, aucune commande de déplacement ne part. La désactivation du module de pilotage laisse disponible le parcours habituel d’acceptation et d’affichage de la salle. [Routes publiques][routes] · [Pilotage actuel][pilotage]

## Accepter une invitation et afficher son volet

1. APIExpose résout le contenu installé, vérifie sa compatibilité et traite l’acceptation auprès du service de session **une seule fois**. Un refus ou un contenu absent suit le comportement actuel. Les règles de salle, l’état des sièges, les traductions et les actions restent dans APIExpose. L’échec de l’affichage local ne modifie pas le résultat d’une acceptation déjà confirmée.
2. En mode classique, conserver l’ouverture actuelle via `OuvrirAsync(..., rejoindre: false)`. Le panneau de salle peut ainsi s’ouvrir avec l’ES de la borne. Conserver également le parcours en jeu, notamment le Havre. La route HTTP publique de réponse à l’invitation conserve sa sémantique actuelle. [Acceptation dans le panneau][invitation] · [Route HTTP multijoueur][route-multi]
3. En mode natif, mémoriser le journal ES, puis envoyer **un** `POST /navigate` qui contient la destination et la définition du volet. Pour une action issue d’un panneau natif, inclure son `id` et son `instance` dans `fromPanel`. L’instance est la séquence de son événement `panel-opened`. Une fenêtre Windows n’a pas d’instance ES. Choisir le moteur d’affichage avant d’ouvrir l’invitation afin de conserver un seul propriétaire de la manette pendant l’interaction.
4. ES vérifie la source, la visibilité du jeu et son appartenance à la collection, positionne la vue puis ouvre le volet après affichage de la sélection. Par défaut, le volet s’ouvre sur la vue. Ajouter `openGameMenu: true` avec une ROM et un volet ancré pour l’attacher au menu d’options natif du jeu. Le jeu reste sélectionné dans ES, prêt pour l’action suivante du joueur.

Exemple d’acceptation dans un panneau ES déjà ouvert. Les identifiants et le chemin sont illustratifs.

```json
{
  "system": "snes",
  "collection": "favorites",
  "path": "./Europe/Exemple.zip",
  "fromPanel": { "id": "invitations", "instance": 123 },
  "panel": {
    "id": "salle.42",
    "title": "Salle de Léa",
    "dock": "left",
    "view": {
      "id": "joueurs",
      "type": "list",
      "children": [{ "id": "hote", "type": "row", "label": "Léa", "cells": ["Prête"] }]
    }
  }
}
```

Le volet peut reprendre les listes, onglets, grilles, détails et actions contextuelles décrits dans le protocole des panneaux. Utiliser des identifiants stables pour chaque entrée. Adresser les mises à jour et la fermeture à l’instance réellement ouverte. Une session native ne doit pas consommer en parallèle les mêmes gestes via le panneau Windows. [Schéma et exemples des panneaux](README.md) · [Audit des fonctionnalités APIExpose](side-panel-parity.md)

## Mise à jour du parcours de salle — APIExpose 1.9.243 (06/12/2026)

La [version 1.9.243][release243], révision `6906893be898ffd395a5fc96554132550eced54f`, supprime l'attente de plusieurs salles, la carte « Votre sélection », le R maintenu et la distinction entre B court et long. Elle maintient le panneau ouvert au-delà de 45 s sans geste. Le passage au menu ES sur le même jeu n'est pas à lui seul un changement de sélection. Aucun de ces changements ne demande un nouveau type de panneau ou d'événement ES. Les versions des capacités restent inchangées.

Pour une intégration native ultérieure :

- Un seul volet de salle pour l'interaction courante. Utiliser un identifiant de volet propre à l'interaction, associer sa séquence d'ouverture à l'identité de la salle et au contexte du jeu, et renouveler le bail par `PATCH /panel/<id>?instance=<n>` avec `{"keepalive":true}` avant expiration (par exemple toutes les 30 s pour le bail par défaut de 120 s). Ne pas confondre l'inactivité de la manette avec une perte de session. Le bail borné reste un mécanisme de sécurité si le client disparaît.
- À la racine, laisser Back fermer le volet nativement et traiter `panel-closed [id,instance,"back"]`, ou fournir une seule action Back press et fermer l'instance par le client. Les deux parcours sont exclusifs ; dans le second, dédupliquer l'action et son événement de fermeture. Les vues imbriquées conservent leur Back local. Ne plus envoyer de binding Back hold distinct ni de binding R pour quitter toutes les salles.
- Distinguer une simple bascule du focus (`game-options-focus`) d'une sortie effective. Écouter la fermeture du volet ou de son menu hôte et les changements de contexte confirmés (`frontend-selection`, dont la collection, le système source et le chemin ; `navigation-completed` pour une navigation demandée). Le retour au carrousel, une autre collection, un autre jeu ou le départ d'un autre jeu peuvent signaler une sortie. Ne pas traiter une indisponibilité transitoire, un menu recouvrant ou une expiration de bail comme une preuve de geste du joueur. Sur rupture ou reset du journal, réconcilier la salle et l'état du frontend avec APIExpose.
- APIExpose, et lui seul, décide si la salle peut être quittée : une salle en lancement, en jeu, terminée, ou dans les six dernières secondes d'un décompte connu reste protégée, de même que le lancement local en cours. L'état distant doit être revalidé avant la mutation et chaque sortie dédupliquée pour la salle et l'instance. La fermeture d'une présentation de lancement ou d'un résultat ne vaut pas demande de quitter la salle. Lors d'un remplacement de volet, distinguer la fermeture technique de l'ancienne instance de l'intention de sortie, afin de ne pas quitter la nouvelle salle par erreur.
- Retirer les cartes « Votre sélection » et « Votre sélection d'aventures » de la composition native fournie par APIExpose ; les notifications d'invitation et de diagnostic restent des overlays génériques passifs. Les options Extended, les autres composants de thème, les modales multi-choix, les onglets et les écrans de résultats ne nécessitent aucune modification du protocole.

La confirmation d'arrivée d'un invité et la limite d'annulation relèvent d'APIExpose et du journal RetroArch, pas du cycle de vie ES. Les nouveaux paramètres de port netplay doivent conserver le chemin de lancement spécialisé tant qu'un transport de paramètres de session n'est pas négocié. Voir [lancement-retrobat.md](lancement-retrobat.md). La scène native v1 ne reste pas superposée à RetroArch une fois le lancement libéré ; le mécanisme de présentation en jeu existant reste nécessaire pour attendre le véritable départ.

Recette complémentaire : laisser un volet ouvert plus de 45 s en renouvelant son bail, utiliser une seule fois Back (court puis long sur deux essais), vérifier l'absence de seconde action et de déplacement de la liste, puis changer de jeu/de collection et vérifier la fermeture de l'ancienne instance. Refaire en phase de décompte protégé, en lancement, à la restauration d'ES et après une coupure du client. Vérifier le nombre de demandes de sortie côté consommateur. Le [test de routage isolé](../external_panel_back.cpp) et le [smoke test d'attente](room_wait_smoke.py) couvrent respectivement les gestes génériques et le bail avec une interface réelle ; ils ne joignent aucune salle réelle.

[release243]: https://github.com/Nelfe80/RetroBat-APIExpose/releases/tag/v1.9.243

## Confirmation, erreurs et reprise

Avant l’envoi, lire `GET /events` et conserver `epoch` et `latest`. HTTP 202 renvoie un `requestId` sous forme de chaîne. Lire ensuite `GET /events?epoch=<epoch>&after=<latest>`, avancer le curseur après traitement et corréler les événements avec l’instance ES et le `requestId`. Une réussite publique vérifiée exige le résultat terminal `command-result [requestId, "navigate", cible, ""]`. La cible est le chemin fourni, ou le système si le chemin est omis. `navigation-completed` donne la vue réellement affichée, le système affiché, la collection, le système source, le chemin et la séquence de sélection. Cette vue peut être identique à celle déjà affichée au départ. Les valeurs de vue retournées sont `systems` et `gamelist`. Pour un volet demandé, `panel-opened [id]` précède la confirmation terminale. Choisir un identifiant de destination propre à cette interaction afin de récupérer sa séquence et de ne pas la confondre avec un autre volet.

| Observation | Décision du client |
| --- | --- |
| HTTP 400, 403, 429 ou 503 sur le POST | Traiter respectivement le corps invalide, l’accès refusé, la file pleine ou l’indisponibilité. Ces réponses ne prouvent pas que la version ES est ancienne. |
| HTTP 404 après une négociation positive | Invalider la négociation. Vérifier à nouveau les capacités pour la prochaine action. |
| Résultat terminal avec cible absente, masquée, hors collection ou invitation périmée | Indiquer la raison. Garder la destination demandée. ES conserve le panneau source lorsqu’il rejette la cible pendant la validation. |
| `frontend-not-ready`, `navigation-busy`, `navigation-interrupted`, expiration ou délai de stabilisation dépassé | Laisser la main au joueur. Certains échecs arrivent après le déplacement ou la fermeture du panneau source. Une nouvelle action doit partir de l’état alors visible. |
| Réponse perdue après envoi, annulation locale, trou dans le journal, `reset: true` ou changement d’`epoch` | Reprendre la lecture de l’état et des événements encore disponibles. Si le résultat terminal ne peut pas être corrélé, l’issue reste indéterminée. Une sélection identique ne prouve pas l’ouverture du volet. Ne rejouer automatiquement ni le POST, ni les touches, ni l’ouverture d’un second volet, ni l’acceptation distante. |

## Recette avant une activation dans APIExpose

| Configuration ou incident | Critère d’acceptation |
| --- | --- |
| Installation existante d’APIExpose avec ES distribué, puis fork avec extension désactivée | Démarrage normal, actions de pilotage existantes, acceptation et volet Windows opérationnels. Aucune requête de mutation vers la nouvelle API. |
| Sonde en échec, JSON partiel ou navigation disponible sans panneaux | Pas de blocage au démarrage. Chaque opération choisit le parcours autorisé. Une invitation conserve un seul volet et une seule acceptation. |
| Capacités complètes et essai activé | Vérifier carrousel, entrée dans la liste, deux ROM homonymes, favoris, collection personnalisée, système regroupé, puis ordre sélection → volet → résultat. |
| Jeu masqué, invitation périmée, perte du focus, réponse perdue, redémarrage et retour sur ES distribué | Aucun lancement de jeu ni geste de compensation. Un redémarrage invalide les anciennes instances. Le retour en mode classique permet de traiter l’invitation suivante. |
| Cabinet RetroBat sous Windows avec manette et thème cible | Vérifier le focus, les gestes courts/longs, les mises à jour du salon et la fermeture du volet dans les deux modes. Refaire la recette en mode simulation et module de pilotage désactivé. |

Le [test reproductible côté ES](navigation_smoke.py) couvre la sélection, les collections et les volets à partir d’un catalogue jetable. Sur le binaire du fork avec l’extension désactivée, les routes ES historiques `GET /systems`, `GET /systems/{système}` et `POST /input` ont répondu HTTP 200. Les routes expérimentales ont répondu 404. Les tests avec l’APIExpose existant et le futur adaptateur relèvent de l’intégration côté consommateur. La recette sur borne reste à effectuer avant activation.

[sonde]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Controllers/SystemStatusController.cs#L118-L128
[routes]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Controllers/EsControllerController.cs#L107-L139
[pilotage]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Infrastructure/EsControllerService.cs#L193-L409
[invitation]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Multiplayer/MultiplayerPanelService.cs#L1722-L1767
[route-multi]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Controllers/MultiplayerController.cs#L73-L81

## Compatibilité des médias de thème (amont #2406 et #2407)

Le port conserve le moteur VLC de RetroBat 8.4.1. Une valeur négative de `roundCorners` applique le rayon absolu au rectangle cible (images et vidéos), tandis que zéro désactive l'arrondi ; les valeurs positives conservent leur sémantique. Les aperçus de dossiers centrent les médias et privilégient l'image du jeu ; en l'absence d'image, le thumbnail reste accepté, y compris pour un dossier ne contenant que des thumbnails. Cela ne change ni les chemins de lancement ni le contrat HTTP/événements/APIExpose.

Recette dynamique : thème classique et thème demandant un rayon négatif, image et vidéo en `maxSize`, rayons zéro et positifs, dossiers mêlant images et thumbnails puis dossiers à thumbnails seuls, navigation manette et restauration du focus après lancement. Le garde source `upstream_safety_guard.py` vérifie les invariants de portage mais ne certifie pas le rendu. Le remplacement de VLC par FFmpeg (#2398) est une évolution distincte, non intégrée dans ce port.


## Listes de thème groupées et bindings de labels (amont #2408 et #2410)

Port ciblé de `4cff0f60` et des bindings de `a9548824`, avec la dépendance de rendu TextList seule de `1c909d80`. Les options `groupBy` et `sortBy` restent facultatives. Les indices publics des listes textuelles et `getObjects()` suivent l'ordre source, même quand les lignes affichées sont réordonnées ; les en-têtes ne sont pas des jeux sélectionnables. Un groupe unique garde la hauteur réelle des lignes sans en-tête, et un thème classique ne conserve pas les paramètres de regroupement du thème précédent. Les valeurs numériques finies sont triées entre elles, puis les valeurs textuelles, avec valeurs manquantes en dernier. Les labels courts et sans icônes préservent les caractères Unicode hors plage des icônes. Les styles classiques `gridgroup` et `listgroup` restent prioritaires. Le complément `d1310ea5` applique, pour les en-têtes sans template, la police et la couleur de `ThemeData::Group` lorsque ce style est actif ; les styles locaux sont ensuite appliqués. La structure et le chargement de `menuGroup` sont déjà présents dans le fork. Un template de groupe reste indépendant du style global ; en l'absence de style global actif, les valeurs classiques sont conservées. L'optimisation de culling SystemView/Carousel et la migration FFmpeg restent hors périmètre.

Recette Windows encore nécessaire : liste vide, un groupe, plusieurs groupes, valeurs numériques et textuelles, tri inverse, groupes épinglés, insertion/suppression, retour à l'ordre source, passage thème groupé/classique, navigation manette et souris, événements de sélection/launch/retour, panneaux et modales NelfePlay. Vérifier les labels avec accents et caractères hors BMP. Ajouter à la recette un thème Carbon avec `menugroup` (Cabin Bold, couleur du groupe), un thème sans style global actif, un thème avec surcharge locale `gridgroup` / `listgroup`, et un `groupTemplate` explicite. Contrôler les polices et couleurs après changement de thème ; le garde source ne constitue pas un test de rendu.
