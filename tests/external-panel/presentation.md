# Affichage piloté par APIExpose dans EmulationStation

APIExpose fournit les textes traduits, les données, les identifiants de choix et la logique métier. EmulationStation (ES) dessine, gère la manette et publie les actions du joueur. Le client peut choisir indépendamment le mécanisme adapté à chaque interaction.

| Besoin | Route et capacité requise dans `GET /caps` |
| --- | --- |
| Afficher une notification ordinaire ou un message à acquitter | Commandes ES existantes `/notify` et `/messagebox`. APIExpose envoie le texte au composant standard, dans les deux configurations. |
| Demander un choix, ouvrir un volet avec listes et onglets | `POST /panel`, `NativePanels: 3`. Le contrat des panneaux précise les capacités requises pour l’ancrage, les arbres et les raccourcis. |
| Montrer un badge ou une progression avec une composition personnalisée pendant la navigation | `POST /overlay`, `PresentationOverlay: 1`. La vue ou le menu garde la manette. |
| Présenter des joueurs avant une partie, synchroniser un lancement, afficher un résultat et proposer une revanche | `POST /scene`, `PresentationScene: 1`. La scène possède la manette et se rapporte au jeu actuellement sélectionné. |
| Alimenter le texte ou la visibilité d’un élément dessiné par le thème | `POST /theme-data`, `ThemeDataBindings: 1`. L’auteur du thème choisit les éléments et les clés. |

## Journal et compatibilité

Le mode natif est facultatif. Sonder `GET http://127.0.0.1:1234/caps` depuis le service local, exiger la capacité de l’usage choisi et `Events: 2`. Lire `GET /events`, mémoriser `epoch` et `latest`, puis suivre `GET /events?epoch=<epoch>&after=<latest>`. L’extension ES requiert le serveur HTTP actif et le réglage `ExternalFrontendApi` activé. Avec ES distribué, une sonde en échec, une capacité inconnue ou une option désactivée, APIExpose conserve son parcours actuel pour cet usage. [Contrat d’intégration optionnelle](contrat-apiexpose.md)

Les commandes acceptent du JSON UTF-8 de 64 Kio maximum. HTTP 202 renvoie un `requestId` chaîne. Corréler ensuite `command-result [requestId, opération, cible, erreur]` dans l’epoch courant. Une erreur vide indique que la commande a été exécutée. Pour les overlays et scènes, la cible est leur `id` et la séquence de leur événement d’ouverture est leur `instance`. Les arguments des événements sont des chaînes, les champs JSON `sequence`, `selectionSequence` et `session` sont des nombres entiers. Les numéros des exemples sont à remplacer par ceux du journal de l’ES actif.

Les champs `state.selection`, `state.availability` et `state.lifecycle` donnent les derniers états connus. Le client suit lui-même les surfaces ouvertes, leurs instances et ses données de thème. En cas de trou dans le journal ou de changement d’epoch, relire ces états. Une commande ou une action métier dont le résultat est devenu indéterminé doit attendre une nouvelle décision explicite. Ceci évite une seconde invitation, un double lancement et l’ouverture de deux interfaces pour la même action.

## Modale de choix et notification passive

Pour demander « Accepter l’invitation de Léa ? », le client peut envoyer ce corps à `POST /panel`. L’absence de `dock` ouvre un panneau centré. Les trois choix ont des identifiants indépendants du texte affiché.

```json
{
  "id": "choix.42",
  "title": "Accepter l’invitation de Léa ?",
  "components": [
    {"id": "accepter", "type": "action", "label": "Oui"},
    {"id": "refuser", "type": "action", "label": "Non"},
    {"id": "ignorer", "type": "action", "label": "Ignorer les invitations de Léa"}
  ]
}
```

Si le joueur choisit le troisième bouton, ES publie par exemple `panel-action ["choix.42","ignorer","120"]`. APIExpose retrouve la demande qui correspond à l’instance 120, applique sa règle et ferme ce panneau. Pour « Oui », le client peut accepter la demande puis envoyer `POST /navigate` avec `fromPanel`, la ROM et le volet de la salle. Aucune sémantique d’invitation n’est requise dans ES. [Définition des panneaux](README.md) · [Enchaînement vers la salle](contrat-apiexpose.md)

L’overlay sert lorsqu’un message peut rester visible pendant que le joueur continue à naviguer. Le corps suivant affiche une progression avec `POST /overlay`.

```json
{
  "id": "progression.42",
  "leaseSeconds": 8,
  "layout": {
    "fadeMs": 150,
    "elements": [
      {"id":"fond","type":"rect","x":0.61,"y":0.06,"w":0.35,"h":0.14,"color":"142333EE"},
      {"id":"titre","type":"text","x":0.63,"y":0.07,"w":0.30,"h":0.06,"text":"Défi du jour · 3/4"},
      {"id":"avance","type":"gauge","x":0.63,"y":0.15,"w":0.30,"h":0.02,"value":0.75,"color":"5BCBA6FF","animateMs":240}
    ]
  }
}
```

ES accepte jusqu’à quatre overlays simultanés, avec des `id` distincts, et les dessine dans l’ordre d’ouverture. La durée de vie `leaseSeconds` est un entier de 1 à 300, 120 par défaut. L’affichage couvre le frontend et ses menus tant que la fenêtre ES a le focus. Les overlays sont masqués pendant une scène plein écran, le jeu, la transition de lancement, la veille ou l’économiseur d’écran. Leur durée de vie continue à courir. Pour une notification qui doit apparaître par-dessus un émulateur, APIExpose conserve son mécanisme en jeu.

| Commande | Corps et événement |
| --- | --- |
| `POST /overlay` | Définition complète. `overlay-opened [id]` donne l’instance par sa séquence. |
| `PATCH /overlay/<id>?instance=<n>` | `{"layout": ...}` remplace la composition entière et émet `overlay-updated [id,instance]`. `{"keepalive":true}` renouvelle uniquement la durée de vie. |
| `DELETE /overlay/<id>?instance=<n>` | Fermeture. `overlay-closed [id,instance,raison]` indique `closed`, `expired` ou `removed`. |

Les opérations du journal sont `overlay.open`, `overlay.patch` et `overlay.close`. Les erreurs usuelles sont `frontend-not-ready`, `overlay-exists`, `overlay-limit`, `overlay-not-found` et `invalid-image`. Une ouverture confirme que la surface a été créée. Seule la scène interactive émet un événement distinct après présentation à l’écran.

## Composition commune aux overlays et aux scènes

`layout.elements` contient de 0 à 64 éléments, peints dans l’ordre du tableau. Utiliser des identifiants uniques dans chaque composition, de 1 à 80 caractères ASCII parmi lettres, chiffres, point, tiret et soulignement. Chaque élément exige `id`, `type`, `x`, `y`, `w` et `h`. Les coordonnées sont des fractions de l’écran, l’origine est en haut à gauche. Largeur et hauteur sont positives et le rectangle doit tenir dans l’écran.

| `type` | Propriétés de présentation |
| --- | --- |
| `rect` | `color` facultative. Couleurs au format `RRGGBBAA`, huit chiffres hexadécimaux, par exemple `00000080` pour un fond noir translucide. |
| `text` | `text` obligatoire, jusqu’à 2 048 octets. `align` accepte `left` (défaut), `center` ou `right`. `fontSize` est une fraction de la hauteur, supérieure à 0 et au plus 0,25 (défaut 0,035). `color` facultative. |
| `image` | `path` obligatoire, absolu, vers un fichier local déjà présent sur la borne, 2 048 octets au plus pour le chemin. PNG, JPG, JPEG, WEBP ou GIF de 8 Mio maximum. L’image est centrée dans le rectangle. APIExpose peut employer cette primitive pour les portraits et les badges. |
| `gauge` | `value` obligatoire de 0 à 1. `color` et `trackColor` règlent le remplissage et le fond. `animateMs` entre 0 et 5 000 interpole une mise à jour de la jauge de même identifiant. |

Quand `GET /caps` annonce `"PresentationMenuFonts": true`, un élément `text` peut aussi porter `"fontRole":"title"` ou `"fontRole":"body"`. ES charge respectivement la police du titre de menu ou du texte de menu du thème actif, à la taille de `fontSize`. Une mise à jour peut changer le rôle d’un élément existant. Sans rôle, ES utilise sa police de présentation habituelle. Le client omet ce champ si la capacité est absente. Les autres valeurs et types de rôle donnent HTTP 400.

`layout.fadeMs` accepte un entier de 0 à 2 000 pour le fondu à l’ouverture. Une mise à jour envoie un instantané complet de `layout`. Renvoyer les éléments qui doivent rester visibles et garder l’identifiant des jauges à animer. La scène emploie un fond noir, l’overlay laisse voir ES entre les éléments.

## Scène avant lancement et écran de résultats

1. Demander la vue du jeu par `/navigate` si nécessaire. Attendre que le frontend soit prêt et que `state.selection` identifie la ROM dans le système ou la collection voulue. Conserver la séquence de cette sélection. ES requiert le jeu visible dans la liste, le focus de la fenêtre et la disponibilité de la manette.
2. Ouvrir une scène avec `POST /scene`. L’exemple ci-dessous se rapporte à la sélection 151. Attendre `scene-opened`, puis `scene-presented` pour cette instance. Le second signal intervient après l’affichage d’une image stabilisée, y compris après le fondu et l’animation des jauges.
3. Quand le joueur choisit une action, APIExpose reçoit `scene-action [id,actionId,instance]`. Il peut actualiser la scène, la fermer ou attendre d’autres participants. Une fois les conditions applicatives remplies, envoyer une seule fois `POST /scene/avant.42/launch?instance=<n>` **sans corps**. ES vérifie l’instance et le jeu, ferme la scène et confie la ROM à son parcours de lancement normal. Les vérifications de l’ES, par exemple la sélection d’une sauvegarde, peuvent encore demander une intervention.
4. La séquence de `game-launching [chemin,système,nom]` est l’identifiant de session. `game-process-starting [session,chemin,système]` précède l’exécution de la commande du système. `game-process-exited [session,chemin,codeSortie]` la suit. Sur RetroBat la commande correspond généralement à emulatorLauncher. `frontend-restored [session,chemin,système]` est publié après réactivation du frontend. La connexion des pairs et la première image de l’émulateur exigent un signal propre au composant qui les observe.
5. Pour les résultats, attendre le retour du frontend prêt et relire la sélection courante. Ouvrir une scène `result` avec le numéro de la session restaurée et la séquence de la sélection correspondant à ce jeu. APIExpose prépare les résultats. Une action de revanche peut emprunter de nouveau la commande de lancement, cette fois sur l’instance de la scène de résultats.

La partie peut ainsi commencer par cet écran de confirmation.

```json
{
  "id": "avant.42",
  "phase": "before-launch",
  "selectionSequence": 151,
  "leaseSeconds": 90,
  "layout": {
    "fadeMs": 250,
    "elements": [
      {"id":"titre","type":"text","x":0.10,"y":0.20,"w":0.80,"h":0.12,"text":"Léa et Sam","align":"center","fontSize":0.08},
      {"id":"etat","type":"text","x":0.10,"y":0.40,"w":0.80,"h":0.10,"text":"Les deux joueurs sont prêts","align":"center"}
    ]
  },
  "actions": [{"id":"jouer","label":"Commencer"},{"id":"annuler","label":"Annuler"}]
}
```

Ce second écran montre les résultats de la session 160, enregistrée au lancement, pour la sélection 183, relevée au retour.

```json
{
  "id": "resultats.42",
  "phase": "result",
  "selectionSequence": 183,
  "session": 160,
  "layout": {
    "elements": [
      {"id":"score","type":"text","x":0.10,"y":0.18,"w":0.80,"h":0.12,"text":"Léa 3 — Sam 1","align":"center","fontSize":0.08},
      {"id":"serie","type":"gauge","x":0.20,"y":0.48,"w":0.60,"h":0.04,"value":0.75,"animateMs":450}
    ]
  },
  "actions": [{"id":"revanche","label":"Revanche"},{"id":"terminer","label":"Terminer"}]
}
```

Les choix sont facultatifs, jusqu’à huit couples `id` et `label`. Chaque `id` est unique parmi les actions de la scène, chaque libellé contient de 1 à 160 octets. ES les dispose en bas de l’écran sur une ou deux rangées. Réserver cette zone dans la composition. Au bouton Retour, ES ferme la scène. Une action personnalisée telle que « Annuler » émet son identifiant et laisse APIExpose décider de la suite. La durée de vie est de 5 à 300 secondes, 120 par défaut.

| Commande ou événement | Effet |
| --- | --- |
| `POST /scene` | `scene.open`. `phase` vaut `before-launch` ou `result`. Fournir `session` uniquement pour `result`. `scene-opened [id,phase,selectionSequence,session]` donne l’instance par sa séquence et utilise `"0"` pour la session avant lancement. |
| `scene-presented [id,instance]` | La composition en cours a été rendue puis présentée avec le jeu attendu et le focus actif. Attendre cet événement avant la libération. Pour synchroniser plusieurs compositions, envoyer un instantané à la fois. |
| `PATCH /scene/<id>?instance=<n>` | `scene.patch`. Envoyer `layout`, `actions` ou les deux. Chaque champ fourni remplace entièrement son contenu. Un changement accepté émet `scene-updated [id,instance]`, puis la composition présentée émet `scene-presented`. `{"keepalive":true}` seul renouvelle la durée. |
| `DELETE /scene/<id>?instance=<n>` | `scene.close`. `scene-closed [id,instance,raison]` distingue notamment `closed`, `back`, `expired`, `interrupted`, `removed` et `launch`. |
| `POST /scene/<id>/launch?instance=<n>` | `scene.launch`. Corps vide. Une instance consommée ne peut lancer qu’une seule fois. Le résultat de la commande confirme la transmission au parcours natif. Corréler séparément le cycle de la partie. |

`selection-changed` indique une sélection périmée. `session-changed` indique que le dernier retour du frontend ne correspond plus à cette partie et à ce jeu. `scene-not-ready` peut s’appliquer avant la première image stabilisée et `scene-not-found` après une fermeture, une expiration ou une instance remplacée. `frontend-not-ready` protège les menus et les transitions déjà actifs. Le lancement v1 prend les paramètres configurés dans ES. Les paramètres réseau propres à une manche, les replays et les captures spécialisées ont leur propre parcours de compatibilité. [Étude du lanceur RetroBat](lancement-retrobat.md)

## Données intégrées au thème

Le thème réserve une place dans sa vue et déclare les propriétés à alimenter. Cet extrait de `theme.xml` ajoute un libellé social à la vue `basic`.

```xml
<view name="basic">
  <text name="salleSociale" extra="true">
    <pos>0.55 0.40</pos>
    <size>0.40 0.10</size>
    <text>{external:salle.titre}</text>
    <visible>{external:salle.visible}</visible>
  </text>
</view>
```

APIExpose publie un instantané avec `POST /theme-data`. Un état global peut gérer, par exemple, l’identité sociale affichée par plusieurs vues. Cet envoi réserve les informations au jeu de la sélection 183.

```json
{
  "selectionSequence": 183,
  "values": {
    "salle.titre": "2 amis jouent à ce jeu",
    "salle.visible": true
  }
}
```

| Règle | Interprétation |
| --- | --- |
| Portée | Avec `selectionSequence`, ES contrôle la sélection et renvoie `selection-changed` si elle est périmée. Sans ce champ, les données sont globales. Chaque envoi remplace atomiquement toutes les valeurs de **sa portée**. `{"values":{}}` efface la portée globale. Un objet vide accompagné de la séquence courante efface la portée de sélection. |
| Priorité | Une clé de sélection masque la clé globale homonyme. Quand la sélection cesse de correspondre, ES efface les valeurs de sélection. La valeur globale redevient alors visible. Une clé absente des deux portées produit du texte vide et une visibilité fausse. |
| Valeurs admises | Jusqu’à 128 clés distinctes de 1 à 80 caractères dans le même alphabet que les identifiants de surface. Valeur chaîne (1 024 octets maximum), booléen ou nombre. Une chaîne vide, `false` et le nombre zéro donnent une visibilité fausse. Une chaîne non vide, y compris `"false"`, donne une visibilité vraie. Pour le texte, nombres et booléens sont rendus sous leur forme JSON. |
| Retour | `command-result [requestId,"theme-data",cible,erreur]`. La cible est `"global"` ou la séquence décimale. Un succès confirme la mise à jour en mémoire. Pour voir la donnée, le thème actif doit référencer la clé. Les propriétés prises en charge sont le texte et la visibilité, avec l’expression entière `{external:salle.titre}`, par exemple. |

APIExpose possède les valeurs et peut republier un instantané à la reconnexion après négociation. Pour conserver les données d’autres modules dans la même portée, les réunir dans un instantané commun avant l’envoi. Une ancienne version d’ES ou un thème qui n’expose pas les clés peut utiliser la présentation APIExpose habituelle. [Test visuel des données du thème](theme_data_smoke.py) · [Test des overlays, des scènes et du parcours de lancement](presentation_smoke.py)
