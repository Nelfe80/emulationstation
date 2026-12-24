# Parcours de lancement RetroBat et intégration d’APIExpose

Pour une partie jouée au premier plan, privilégier **APIExpose → EmulationStation → commande du système RetroBat → emulatorLauncher → émulateur**. APIExpose prépare la session et son interface. ES possède la sélection, la manette et la transition. Le lanceur de RetroBat choisit et configure l’exécutable selon le système. Cette répartition fonctionne aussi pour un système dont l’émulateur est autonome.

## Ce qui existe

Le modèle officiel de `es_systems.cfg` appelle généralement `emulatorLauncher.exe` avec le système, l’émulateur, le cœur, la ROM, les paramètres manettes et la fiche XML du jeu. Le fork ES développe les variables de la commande configurée, signale le début de sa prise en charge, attend la fin du processus et restaure le frontend. Une installation ayant personnalisé cette commande conserve son propre parcours. [Configuration officielle RetroBat][cfg] · [Préparation de la commande dans ES](../../es-app/src/FileData.cpp)

Dans le lanceur officiel étudié, les options de ligne de commande s’appliquent après les réglages globaux, système et jeu. Le générateur Libretro traite notamment les contrôleurs, le cœur, la configuration de RetroArch et le netplay. Il connaît les modes hôte, client et spectateur, ainsi que la session de relais avec une version compatible de RetroArch. Il appelle l’émulateur, attend sa sortie et effectue son nettoyage. La prise en charge de `core_proxy` pour charger un wrapper associé à un cœur figure déjà dans le dépôt officiel. Vérifier la version effectivement installée sur la borne. [Lanceur officiel audité][launcher] · [Générateur Libretro][libretro] · [Intégration de core_proxy][proxy]

| Usage constaté dans APIExpose | Chemin actuel | Conséquence pour une évolution |
| --- | --- | --- |
| Commande de jeu ordinaire | Quand le choix d’émulateur et de cœur est laissé à ES, APIExpose peut envoyer le chemin à `POST /launch` sur ES. | Le lanceur et les mappings de la borne sont déjà utilisés si c’est la commande de ce système. L’ancienne route répond à l’envoi, sans corrélation de session. |
| World Scoring avec cœur imposé, Speedrun et autres parties préparées | APIExpose sait appeler directement **emulatorLauncher** avec des options pour cette partie. | RetroBat participe déjà au lancement ; ES ne possède pas cet appel direct. Le transfert vers ES devra préserver exactement le cœur et les paramètres métier choisis. |
| Multiplayer et Adventure | Les sessions préparées peuvent appeler le lanceur avec des paramètres hôte/invité. Le chemin netplay classique peut aussi passer par ES avec des réglages temporaires. | Pour faire de l’ES le propriétaire de ces parties, il faut transporter les options d’une seule session, sans laisser de réglage temporaire pour la partie suivante. |
| Lecture interactive d’un replay BSV | APIExpose démarre RetroArch avec le cœur de lecture, le fichier BSV (`-P`), une configuration de session et la sortie en fin de lecture. | Un parcours équivalent via le lanceur devra conserver ces paramètres, l’identité du cœur et l’isolation des données du joueur. |
| Rendu vidéo et spectateur de capture lancé en parallèle | APIExpose peut démarrer une autre instance de RetroArch avec configuration, journal, enregistrement et suivi de processus propres. | Préserver l’indépendance de cette instance et le focus de la partie principale. Le mode spectateur réseau du lanceur et le rôle de capture en parallèle ont des contraintes distinctes. |

Sources APIExpose figées pour cette étude : [commande publique][commands], [netplay et création du processus][netplay], [Multiplayer][multi], [Speedrun][speed], [lecture de replay][playback], [rendu vidéo][render] et [spectateur de capture][spectator].

## Synchronisation fournie par le fork ES

Une application locale peut ouvrir une scène `before-launch` pour la sélection stabilisée. ES émet `scene-action` quand le joueur valide un choix et `scene-presented` une fois la composition présentée. Après sa propre préparation, l’application libère **cette instance** par `POST /scene/<id>/launch?instance=<n>`. ES vérifie la scène et le jeu, consomme l’instance puis utilise son lancement natif. Les vérifications habituelles d’ES (compatibilité, BIOS, sauvegardes selon la configuration) continuent de s’appliquer.

Cette v1 lance le jeu avec les paramètres déjà configurés dans ES. Elle ne modifie aucun réglage global et le corps de la commande de libération est vide. Une validation dans le panneau, la réception HTTP 202 et l’acquittement de `scene.launch` sont trois signaux différents. Seuls les événements de lancement ultérieurs établissent qu’ES a atteint l’étape correspondante. L’ouverture de la scène est explicite. Un lancement ordinaire depuis ES conserve sa transition habituelle.

`game-launching` donne une séquence utilisée comme identifiant de partie. `game-process-starting` et `game-process-exited` encadrent la commande d’ES, qui est normalement le **lanceur** sur RetroBat. Le premier ne confirme ni la première image de RetroArch ni l’arrivée d’un pair. Après `frontend-restored`, attendre que le frontend et la sélection soient à nouveau prêts avant d’ouvrir une scène de résultats liée à cette session, à ce jeu et à cette sélection. Le client peut alors envoyer les statistiques ou répondre à une action de revanche. Préserver la distinction entre « fin de l’émulateur », « fin du nettoyage du lanceur » et « ES peut afficher un écran ». APIExpose dispose déjà d’un suivi des descendants du processus pour certaines parties qu’il lance lui-même. [Suivi actuel de la fin de partie][end]

## Delta APIExpose 1.9.243 (06/12/2026)

La [révision publiée][release243] garde le lancement spécialisé existant et ajoute aux arguments d'emulatorLauncher, pour hôte et invité, `-netplay_device_layout custom_slot -netplay_custom_slot <ports>`. Les ports sont des entiers uniques de 1 à 16, triés et séparés par un souligné (par exemple `2_4`). Le lanceur RetroBat récent réécrit sinon les options `netplay_request_device_pN` ; APIExpose conserve également sa préparation du fichier de configuration pour les versions antérieures du lanceur. La résolution des places et leur validation restent dans APIExpose. Voir [MultiplayerLaunchPlan][plan243] et [ses tests][planTests243].

Pour un éventuel lancement spécialisé via ES, les deux options doivent faire partie du futur contrat typé de session, sans concaténation libre de commande ni modification persistante de la configuration. La capacité `PresentationScene: 1` et le lancement ordinaire ne les acceptent pas. Ne pas migrer une manche qui exige ces arguments vers `/scene/.../launch` v1 : conserver le chemin existant via emulatorLauncher. Cette mise à jour ne nécessite donc pas de changement de binaire ES ni d'emulatorLauncher dans le présent lot.

Le véritable départ côté hôte dépend de la présence des invités dans le journal RetroArch (joueurs ayant effectivement rejoint leurs ports, pas seulement lien de relais). APIExpose annonce `guests_in_at` après ce constat. Le délai de garde est plafonné à 140 s depuis l'observation du lancement de la salle, avec une autre limite de tenue de 150 s ; le délai du site n'est pas un délai ES. Sans invité, APIExpose annule la rencontre au lieu de libérer l'hôte seul. La présentation de lancement doit rester pilotée par APIExpose ; une scène ES consommée au lancement ne peut pas rester visible par-dessus l'émulateur. Ne pas déduire le succès d'un match de `game-process-starting` ni confondre l'annulation avec une fermeture ordinaire de panneau.

Recette à conserver pour le futur transport de session : hôte en place 2, invité en place 1, ports multiples si le profil les prévoit, lanceur ancien et récent ; vérifier les ports réellement attribués, une connexion au relais sans arrivée réelle, une arrivée dans le délai et une annulation sans invité. À la restauration d'ES, distinguer la notification d'annulation d'un résultat de partie jouée. Aucun de ces effets métier n'est exécuté par ES.

[release243]: https://github.com/Nelfe80/RetroBat-APIExpose/releases/tag/v1.9.243
[plan243]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/6906893be898ffd395a5fc96554132550eced54f/src/RetroBat.Api/Multiplayer/MultiplayerLaunchPlan.cs
[planTests243]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/6906893be898ffd395a5fc96554132550eced54f/tests/RetroBat.Api.Tests/MultiplayerLaunchPlanTests.cs

## Suite de l’intégration NelfePlay

Le fork ES propose désormais la capacité optionnelle `LaunchSession: 1` pour remettre une session NelfePlay préparée au lanceur Windows. Le protocole, les acquittements, les contrôles du binaire associé et la reprise figurent dans le [contrat d’intégration](contrat-apiexpose.md#lancement-dune-session-nelfeplay-sur-windows). Le manifeste porte les paramètres réseau et le cœur. Les modes replay, rendu et capture parallèle conservent leurs parcours spécialisés.

## Perspectives pour les autres modes spécialisés

1. **ES et APIExpose** — Chaque extension à un autre mode nécessite un profil identifié et pris en charge par le lanceur installé. La scène v1 continue de libérer une partie configurée dans ES.
2. **emulatorLauncher** — Le jeu ordinaire et le netplay que le générateur sait déjà produire n’exigent pas de changement du lanceur. Pour faire migrer la lecture BSV, le rendu et le spectateur isolé, il faudrait exposer ou certifier des profils dédiés : lecture jusqu’à la fin du film, configuration privée, destination de capture, comportement du focus et identification du processus enfant. Le générateur officiel audité ne propose pas de contrat commun couvrant cet ensemble.
3. **Cycle de vie** — Si la synchronisation exige un émulateur prêt, une première image ou des pairs connectés, la confirmation doit provenir du composant qui peut les observer, avec un identifiant de session. En cas de réponse perdue, relire le journal et l’état connu avant toute nouvelle décision. Un lancement automatique de secours après une réponse ambiguë peut créer deux émulateurs.
4. **Compatibilité** — Sur ES historique, avec l’extension coupée ou avec des capacités partielles, garder le chemin APIExpose déjà éprouvé pour l’action concernée. La désactivation du mode expérimental permet de retrouver le comportement habituel de la borne.

La recette sur borne Windows doit vérifier les mappings réels, le chemin du cœur et du wrapper, les jeux en dossier `.game`, une sortie normale et une erreur du lanceur. Pour le netplay, contrôler le rôle et la connexion du pair. Pour les replays et le spectateur, contrôler la fin de lecture, la capture et l’isolement des sauvegardes. Le test automatisé du fork emploie un programme témoin configuré comme commande système. Il vérifie la sélection, les arguments, la session et le nombre de lancements. Cette recette est distincte de l’exécution de RetroBat installé sur une borne.

[cfg]: https://github.com/RetroBat-Official/retrobat/blob/main/system/templates/emulationstation/es_systems.cfg
[launcher]: https://github.com/RetroBat-Official/emulatorlauncher/blob/a3e1a59355b0c0cafed0766a3a4c0d7a2e967ffd/emulatorLauncher/Program.cs
[libretro]: https://github.com/RetroBat-Official/emulatorlauncher/blob/a3e1a59355b0c0cafed0766a3a4c0d7a2e967ffd/emulatorLauncher/Generators/LibRetro.Generator.cs
[proxy]: https://github.com/RetroBat-Official/emulatorlauncher/pull/1397
[commands]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Controllers/CommandsController.cs
[netplay]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Netplay/NetplayLaunch.cs
[multi]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Multiplayer/MultiplayerLaunchService.cs
[speed]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Speedrun/SpeedrunSessionService.cs
[playback]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Replay/Playback/ReplayPlaybackService.cs
[render]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Replay/Video/ReplayVideoRenderer.cs
[spectator]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Multiplayer/MultiplayerSpectateur.cs
[end]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Infrastructure/FinDuJeuDirect.cs

## Backport du signal de sélection pour le lancement HTTP classique

Le changement amont [c0b74d4c](https://github.com/RetroBat-Official/emulationstation/commit/c0b74d4c6964a6b82183c80e4229feb8ed6b47d7) expose la capacité facultative `GameSelectedOnLaunch: true`, y compris quand Extended est désactivé. Pour un `POST /launch` dont le chemin correspond exactement à un jeu, ES émet `game-selected` sur le thread UI, juste avant le lancement ordinaire, avec le système source, le chemin du jeu et son nom. Ce signal actualise notamment les médias de sélection ; il ne signifie pas que le jeu est effectivement démarré, ne déplace pas le curseur et ne change ni les options du lanceur ni le contrat `/launch-session`. Un client compatible ES classique ne doit pas exiger cette capacité. Le test statique vérifie l'ordre de l'événement et la capacité ; une recette Windows reste nécessaire pour contrôler les médias, le lancement et le retour à ES.

## Systèmes parents de groupes et lancement HTTP classique

Backport de [#2395](https://github.com/RetroBat-Official/emulationstation/pull/2395), révision amont 3c3cfa85. Un système réel qui regroupe d'autres systèmes reste éligible à `POST /launch` pour ses propres ROM. Les collections et groupes synthétiques non jouables restent exclus. La recherche demeure une égalité de chemin et conserve l'événement de sélection sur le thread UI, sans modification de `/launch-session`, des capacités ou des arguments du lanceur. Recette Windows à effectuer : parent réel avec un jeu propre et un enfant, groupe synthétique, collection, chemin exact absent, Extended activé/désactivé, événement unique puis retour à ES. Le regroupement des variantes de ROM (PR #2143) n'est pas intégré par ce backport.

## Métriques des polices et caractère DEL

Backport adapté de [#2399](https://github.com/RetroBat-Official/emulationstation/commit/f16cd5b77746d2e83a1eb01eb5658e5efdccb00e) : la branche 8.4.1 initialise encore les glyphes ASCII immédiatement. Exclure DEL (U+007F) du préchargement et du calcul de hauteur, même si ce glyphe est demandé ultérieurement, tout en conservant les caractères imprimables U+0020 à U+007E. Aucun changement de capacité, de police négociée, de protocole de lancement ou de comportement métier. Recette Windows : vérifier hauteurs, alignements et absence de rognage des panneaux, modales et notifications Carbon, avec polices menu et classiques. Le garde statique ne remplace pas ce contrôle visuel.


## Compatibilité des thèmes Carbon récents : groupes, conditions et composants réutilisables

Révisions amont : [#2397](https://github.com/RetroBat-Official/emulationstation/commit/524720a75f386ce6628a096e55312ec5d0c4826a) (c61a936c, eee2346b) et [#2400](https://github.com/RetroBat-Official/emulationstation/commit/99d3230d7b45bebe0b17f12bb03be3c13975a765) (7f222d39). Le thème Carbon officiel e7bf3db3 utilise désormais groupTemplate et des expressions à plusieurs conditions. Le paquet continuous-master a été actualisé le 24 décembre 2026 ; la distribution stable reste RetroBat 8.4.1.

Backport limité aux en-têtes de grille, à l'évaluateur d'expressions et aux imports de templates. Le groupe expose uniquement name et count au thème ; sans groupTemplate, le rendu gridgroup classique reste utilisé. Les imports de templates sont facultatifs, les templates inconnus/récursifs sont ignorés et leur état est réinitialisé au rechargement. Pas de modification des commandes HTTP, des capacités externes, du focus, des événements, des arguments emulatorLauncher ou des règles métier. Le regroupement des variantes de ROM reste hors de ce backport.

Recette dynamique à exécuter sur Windows :
- Carbon e7bf3db3, groupgrid : libellés, nombre de systèmes, traductions, navigation système/collection, changement de thème puis retour, pas de régression de sélection ni de focus.
- Thème classique sans groupTemplate : en-tête gridgroup et navigation identiques, Extended activé/désactivé.
- Thème v7 : template simple, import imbriqué, surcharge d'attributs, template inconnu, import récursif, rechargement et clone de vue ; absence de blocage. Deux conditions ternaires indépendantes dans un texte doivent être résolues.
- Galerie Carbon des panneaux, modales et notifications à 1280x1024 ; banc APIExpose avec DataPack et lancement/retour, netplay hôte P2/invité P1, solo Nestopia. Le garde statique et la galerie ne certifient pas à eux seuls les nouveaux scénarios de thème ou le parcours dynamique.

## Imports de templates typés

Backport de [#2402](https://github.com/RetroBat-Official/emulationstation/pull/2402), commit 9566ac9681a7bd60073009913ebe22dbd4be7bb1, master 1554c079ca956da8e03870d5ba244e97a6ed76f3 (24 décembre 2026). Un template peut déclarer `type` pour choisir le nom XML du composant importé ; sans attribut, le comportement `container` est conservé. L'attribut de déclaration `type` n'est pas recopié comme propriété du composant. Les surcharges de l'import, les filtres et la protection des imports récursifs restent inchangés. Aucun changement de capacité externe ni du protocole de lancement.

Recette Windows complémentaire : thème v7 avec template sans type, template type="text" avec propriété texte et surcharge à l'import, import typé imbriqué, template inconnu/récursif, rechargement du thème ; vérifier le type et le rendu effectifs ainsi que le focus/navigation. Le garde source ne remplace pas cette recette dynamique. La PR #2401 (initialisation différée de la table pinyin, optimisation indépendante) n'est pas incluse.
