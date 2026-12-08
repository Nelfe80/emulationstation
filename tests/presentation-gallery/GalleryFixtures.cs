using RetroBat.Api.Leaderboard;
using RetroBat.Api.Multiplayer;
using RetroBat.Api.MassRun;
using RetroBat.Api.Speedrun;
using static RetroBat.Api.Leaderboard.LeaderboardOverlayService;
using View = RetroBat.Api.Leaderboard.LeaderboardPanelModel.Vue;

internal sealed record GalleryCase(string Id, string Family, string Label, object Model, bool Native = true);

internal static class GalleryFixtures
{
    private static readonly Aide[] Browse = [new("dpad_leftright", "Onglet"), new("dpad_updown", "Choisir"), new("b", "Retour")];
    private static readonly string[] Handles = ["Ada", "Sam", "Kim", "Lou", "Jo", "Tao"];

    internal static IEnumerable<GalleryCase> Create(string rom) =>
        Ranking(rom).Concat(Multiplayer(rom)).Concat(Adventure(rom)).Concat(Challenges(rom)).Concat(Specialized(rom));

    private static IEnumerable<GalleryCase> Ranking(string rom)
    {
        var model = new LeaderboardPanelModel();
        model.Ouvrir(salleConnue: true, villeConnue: false, paysConnu: false, aDesRecords: true);
        model.PoserLesEvenements(true);
        // Exercise every rule position the model supports with distinct, labelled example divisions.
        string[] rules = ["1lc", "1cc-multi", "1cc-power-up", "1lc-power-up", "1cc-super",
            "1lc-super", "1cc-multi-super", "1cc-multi-power-up"];
        model.PoserLesRegles(LeaderboardPanelModel.PlacesDeRegle);
        string Name(View v) => v switch
        {
            View.MesRecords => "MES RECORDS",
            View.CetteBorne => "CETTE BORNE",
            View.MaSalle => "MA SALLE",
            View.LiveEtContest => "LIVE & CONTEST",
            _ => "MONDE"
        };
        var titles = LeaderboardInputService.NomsDesOnglets(model.Onglets, Name);
        var badges = model.Onglets.Select(v => LeaderboardPanelModel.EstUneRegle(v)
            ? LeaderboardInputService.LibelleDeRegle(rules[(int)v - (int)View.AutreRegle1], rules)
            : v == View.Monde ? "1CC" : "").ToArray();
        var rows = Handles.Select((n,i) => new LeaderboardClient.Ligne(i + 1, n, 674320L - i * 32120,
            i < 3 ? "Paris" : "Lyon", i == 1 ? "CH" : "FR", i < 3 ? "Arcade Nord" : "Arcade Sud",
            i != 3, i < 2 ? "fixture-replay-" + i : null, "08/12/2026", i == 0, "Arcade", n.ToLowerInvariant(),
            Clear: i == 0)).ToArray();
        var ranking = new Contenu("Bubble Bobble", titles, 0, rows, 0, "", false, true, Browse,
            [new("a", "Voir le replay")], "World Scoring", "Replay", "Podium", "Classement",
            ["Premier", "Deuxième", "Troisième"], "Défier", "Ma place", "Suivre", "Suivi", false, "y", "x",
            RangsPrecedents: new Dictionary<string,int>{{LeaderboardRankHistory.Cle(rows[0]), 3}, {LeaderboardRankHistory.Cle(rows[1]), 1}},
            Pseudo: "Ada", EnLigne: true, DefierMode: "1CC", Pastilles: badges) { NativeRom = rom };
        for (var i = 0; i < model.Onglets.Count; i++)
        {
            var view = model.Onglets[i];
            var content = ranking with { OngletCourant = i };
            if (view == View.LiveEtContest)
            {
                var live = new Evenement("DIRECT", "Sam", "Bubble Bobble · 1CC", true, [new("a","Regarder"),new("y","Rejoindre")]);
                var contest = new Evenement("CONTEST", "Défi du mardi", "Arcade Nord · Inscriptions ouvertes", false, [new("a","Voir")]);
                content = content with { Lignes = [], Evenements = [live,contest], ActionsDeLaLigne = [] };
                yield return new("world-live", "world-scoring", "Live & Contest · direct sélectionné", content);
                yield return new("world-contest", "world-scoring", "Live & Contest · contest sélectionné", content with { LigneCourante = 1 });
            }
            else if (view == View.MesRecords)
            {
                var local = new[] { rows[0], rows[0] with { Rang = 2, Valeur = 264980, ReplayId = null, Quand = "07/12/2026",
                    Scelle = false, EnAttente = true, Grise = true, Motif = "En attente de publication", Clear = false } };
                yield return new("world-my-records", "world-scoring", "Mes records", content with { Lignes = local, SansPodium = true });
            }
            else if (view == View.MaSalle)
                yield return new("world-venue", "world-scoring", "Ma salle", content with { Lignes = rows.Take(3).ToArray() });
            else if (view == View.Monde)
            {
                yield return new("world-world", "world-scoring", "Monde · score certifié, replay, variation de rang", content);
                yield return new("world-no-scores", "world-scoring", "Monde · aucun score", content with { Lignes = [], LigneCourante = -1,
                    Message = "Aucun score pour ce jeu", ActionsDeLaLigne = [] });
                yield return new("world-wait", "world-scoring", "Attente du replay", content with {
                    Attente = "Préparation du replay", AttenteTitre = "Bubble Bobble", AttenteDetail = "Lecture en préparation" }, false);
            }
            else if (LeaderboardPanelModel.EstUneRegle(view))
            {
                var rule = rules[(int)view - (int)View.AutreRegle1];
                yield return new("world-rule-" + rule, "world-scoring", "Règle · " + badges[i], content);
            }
        }
        // This slot is supported but currently coalesced with My Records in ordinary installations.
        var cabinet = new LeaderboardPanelModel();
        cabinet.Ouvrir(true, false, false, false);
        var cabinetNames = LeaderboardInputService.NomsDesOnglets(cabinet.Onglets, Name);
        yield return new("world-cabinet", "world-scoring", "Cette borne · variante conditionnelle du modèle",
            ranking with { Onglets = cabinetNames, OngletCourant = 0, Pastilles = null, Lignes = rows.Take(1).ToArray() });
    }

    private static JoueurMultiplayer[] Seats() =>
        [new("Ada","FR","E34B49",true,true,true,MultiplayerPanelService.Barres(24),"Prête","HÔTE", Place:1) { RttMs=24 },
         new("Sam","CH","4285EB",false,false,true,MultiplayerPanelService.Barres(72),"Prêt", Place:2) { RttMs=72 },
         new("Kim","BE","9A72EF",false,false,true,MultiplayerPanelService.Barres(118),"En attente", Place:3) { RttMs=118 },
         new("Lou","CA","E6AA4A",false,false,true,MultiplayerPanelService.Barres(174),"Prête", Place:4) { RttMs=174 }];

    private static ContenuMultiplayer Room(string rom, IReadOnlyList<string> tabs, string family) =>
        new ContenuMultiplayer(tabs, 0, true, "CO-OP", "Session entre amis", "4/4", null, Seats(), 1,
            "", "", [..Browse, new("a", "Confirmer"), new("y", "Inviter")], Pseudo: "Ada", EnLigne:true,
            Disposition:DispositionDesJoueurs.Grille) { NativeRom = rom, NativeRoom = "room-17", NativeFamily = family };

    private static IEnumerable<GalleryCase> Multiplayer(string rom)
    {
        var tabs = MultiplayerPanelModel.Onglets.Select(MultiplayerPanelModel.Titre).ToArray();
        var room = Room(rom,tabs,"multiplayer");
        var friends = Seats().Skip(1).Select(p => p with { Place=null, Etat="En ligne", Hote=false }).ToArray();
        yield return new("multiplayer-invite","multiplayer","Inviter des amis",room with
            { Lignes=friends, LigneCourante=0, Disposition=DispositionDesJoueurs.Liste, Compte="", Info="Amis disponibles" });
        yield return new("multiplayer-friends","multiplayer","Salle entre amis · quatre places",room with { OngletCourant=1 });
        yield return new("multiplayer-public","multiplayer","Salle publique · deux places",room with { OngletCourant=2,
            Lignes=Seats().Take(2).ToArray(), Compte="2/2", Info="Match public", Disposition=DispositionDesJoueurs.Colonnes });
        yield return new("multiplayer-characters","multiplayer","Salle entre amis · choix du personnage",room with {
            OngletCourant=1, Selection=[new(null,"Marco"),new(null,"Tarma")], SelectionCourante=0,
            Lignes=Seats().Select((p, i)=>p with { Personnage=i==0?"Marco":"Tarma", ChoixModifiable=i==0 }).ToArray(),
            LigneCourante=0 });
        yield return new("multiplayer-no-friends","multiplayer","Inviter · aucun ami disponible",room with { OngletCourant=0,
            Lignes=[], LigneCourante=-1, Compte="", Message="Aucun ami en ligne", Disposition=DispositionDesJoueurs.Liste });
        yield return new("multiplayer-countdown","multiplayer","Salle · décompte avant partie",room with { OngletCourant=1,
            DecompteFinUtc=DateTime.UtcNow.AddMinutes(8) }, false);
    }

    private static IEnumerable<GalleryCase> Adventure(string rom)
    {
        var tabs = MultiplayerPanelService.OngletsAventure("INVITE","Descente à Tristram","NEW ADVENTURE","MY ADVENTURES","HEROES");
        var room = Room(rom,tabs,"adventure") with { Badge="ADVENTURE", Info="Diablo", Compte="2/4" };
        var friends = Seats().Skip(1).Select(p=>p with { Place=null, Etat="En ligne", Hote=false }).ToArray();
        yield return new("adventure-invite","adventure","Inviter",room with { Lignes=friends, LigneCourante=0, Disposition=DispositionDesJoueurs.Liste });
        yield return new("adventure-new","adventure","Nouvelle aventure",room with { Onglets=MultiplayerPanelService.OngletsAventure(
            "INVITE",null,"NEW ADVENTURE","MY ADVENTURES","HEROES"), OngletCourant=1, Info="Créer une aventure", Compte="1/2",
            Lignes=Seats().Take(1).ToArray(), LigneCourante=0, Disposition=DispositionDesJoueurs.Colonnes });
        yield return new("adventure-room","adventure","Salle de l’aventure nommée",room with { OngletCourant=1 });
        var adventures = room with { OngletCourant=2, Compte="", Lignes=[], LigneCourante=0,
            ListeDAventures=[new("Descente à Tristram","08/12/26","2/4"),new("Les catacombes","06/12/26","3/4")],
            FicheDeLAventure=[new("Jeu","Diablo"),new("Dernière session","Niveau 3 · Catacombes"),new("Amis","Ada, Sam")],
            ColonnesDeLaListe=["DATE","JOUEURS"] };
        yield return new("adventure-my-adventures","adventure","Mes aventures · fiche",adventures);
        yield return new("adventure-heroes","adventure","Héros du joueur",adventures with { OngletCourant=3, Info="Mes héros",
            ColonnesDeLaListe=["CLASSE","NIVEAU"], FicheDeLAventure=[], ListeDAventures=[
            new("Arden","Guerrier","12"),new("Iris","Voleuse","7"),new("Malek","Sorcier","4",Grise:true)] });
        yield return new("adventure-haven","adventure","Héros présents dans le havre",adventures with { OngletCourant=3, Info="Havre · inviter un héros",
            ColonnesDeLaListe=["CLASSE","NIVEAU"], FicheDeLAventure=[], ListeDAventures=[new("Mira","Voleuse","9"),new("Solas","Sorcier","11")] });
    }

    private static IEnumerable<GalleryCase> Challenges(string rom)
    {
        var tabs = Enum.GetValues<DefisPanelModel.Onglet>().Select(DefisPanelModel.Titre).ToArray();
        var types = new[]{"GLOBAL","ANY%","100%","NIVEAUX","BOSS","MONDES"};
        var trial = new ContenuDefis(tabs,3,true,false,["RECORD","TOI"],
            [new("Niveaux",Groupe:true),new("Green Hill · Acte 1","0:42.75","0:47.48",Marque:"reussi"),
            new("Green Hill · Acte 2","0:54.31","1:12.05"),new("Boss",Groupe:true),new("Robotnik","0:18.36","—")],
            1,[new("Départ","Début du niveau"),new("Objectif","Atteindre le panneau"),new("Chrono","Temps au passage du panneau")],
            new("a","Lancer le speedrun"),Browse,Pseudo:"Ada",EnLigne:true) { NativeRom=rom, ThemeView="speedruns" };
        yield return new("challenges-speedruns","challenges","Speedruns",trial);
        yield return new("challenges-training","challenges","Training",trial with { OngletCourant=1, ThemeView="training",
            Colonnes=["","JOUÉ"], Lignes=[new("Niveaux",Groupe:true),new("Green Hill · Acte 1","","5 fois"),new("Marble · Acte 1","","2 fois")],
            Action=new("a","Lancer l’entraînement"), Bandeau="Hors classement" });
        yield return new("challenges-challenges","challenges","Challenges",trial with { OngletCourant=2, ThemeView="challenges", Bandeaux=true,
            Colonnes=[], Lignes=[new("Règles spéciales",Groupe:true),
                new("Sans grenade","Record 73 200","Toi 58 100", Regle:"Finir la mission sans grenade", Mesure:"AUX POINTS", Badge:"TENTÉ × 3", Marque:"tente"),
                new("Le gardien en une vie","Record 0:24.15","Toi 0:30.87", Regle:"Vaincre le boss en une vie", Mesure:"AU TEMPS", Badge:"RÉUSSI", Marque:"reussi")],
            Fiche=[new("Objectif","Atteindre la fin de la mission",true),new("Interdit","Utiliser une grenade")],
            Action=new("a","Lancer le challenge") });
        for (var i=0;i<types.Length;i++)
        {
            var records = trial with { OngletCourant=0, ThemeView="records", LigneCourante=1, Fiche=[], Action=new("x","Type de record"),
                Types=types, TypeCourant=i, LigneEpinglee=1, Colonnes=["",i==0?"RECORDS":"TEMPS"],
                Lignes=i==0 ? [new("1   Sam","","12"),new("2   Ada","","8"),new("3   Kim","","6")] :
                    [new("1   Sam","","0:42.75"),new("2   Ada","","0:47.48"),new("3   Kim","","0:54.31")],
                Bandeau=i==0?"Nombre de records détenus":"Classement de l’épreuve" };
            yield return new("challenges-records-"+new[]{"global","any","full","levels","bosses","worlds"}[i],"challenges","Records · "+types[i],records);
        }
        var ghosts=trial with { Selecteur=new("Fantômes",[new("Afficher le fantôme","Oui"),new("Source","Record personnel"),
            new("Opacité","10 %"),new("Repère","Cercle")],1), Action=null };
        yield return new("challenges-ghosts","challenges","Speedruns · réglages des fantômes",ghosts);
        var rooms = new[]{
            new SalleMassRun("Inscriptions ouvertes",true,"Super Mario Bros. · Niveau 4-1","Coureurs inscrits","12","Fin des inscriptions","01:42","Élimination à la première mort"),
            new SalleMassRun("Inscriptions closes",true,"Super Mario Bros. · Niveau 4-1","Coureurs inscrits","12","Départ dans","00:42","Élimination à la première mort"),
            new SalleMassRun("Course en cours",true,"Super Mario Bros. · Niveau 4-1","Arrivés","3/12","Temps de course","02:18","Élimination à la première mort")
        };
        for(var i=0;i<rooms.Length;i++)
            yield return new("challenges-mass-run-"+new[]{"open","waiting","racing"}[i],"challenges","Mass Run · "+rooms[i].Etat,
                trial with { OngletCourant=4, ThemeView="mass-run", MassRun=rooms[i], Lignes=[], LigneCourante=-1, Colonnes=[], Fiche=[],
                    NativeContext="gallery-room-17", Action=i==0?new("y","Rejoindre la course"):null });
        yield return new("challenges-empty","challenges","Speedruns · aucune épreuve",trial with { Onglets=["SPEEDRUNS"],
            OngletCourant=0, LigneCourante=-1, Lignes=[],Fiche=[],Colonnes=[],Action=null,Message="Aucune épreuve ouverte pour ce jeu" });
    }

    private static IEnumerable<GalleryCase> Specialized(string rom)
    {
        ContenuMultiplayer Screen(EcranDeLancement? launch = null, EcranDeFin? result = null) =>
            new ContenuMultiplayer(["Session"],0,false,"","","",null,[],-1,"","",[],PleinEcran:true,Lancement:launch,Fin:result) { NativeRom=rom };

        var stats = Seats().Take(2).Select((p,i)=>p with { Gagnant=i==0, Issue=i==0?"Victoire":"Défaite",
            Stats=[new("Coups",i==0?"18":"12"),new("Dégâts",i==0?"288":"90")], Cote=i==0?"ELO 1416":"ELO 1384",
            Evolution=i==0?"+16":"-16" }).ToArray();
        yield return new("multiplayer-damage","multiplayer","Partage des dégâts · volet de bilan historique",
            Room(rom,["VICTOIRE"],"multiplayer") with { Lignes=stats,LigneCourante=-1,Compte="",Disposition=DispositionDesJoueurs.Colonnes,
                PartageDesDegats=new(288/378d,"E34B49","4285EB","DÉGÂTS INFLIGÉS"), Info="Durée 01:01", NousAvonsLaMain=false,
                Aides=[new("a","Revanche"),new("b","Fermer")] },false);

        static string Fallback(string key,string value) => value;
        var beginning = new DepartDuScore("galerie-score","Ketsui",null,"1CC",false,"Ada","FR",1104200,16,212,
            new(3,"Sam","CH",1310900,false),"scoring_certifiable");
        yield return new("world-launch","world-scoring","Préparation du score certifié 1CC",
            Screen(launch:WorldScoringEcrans.ComposerLeDepart(beginning,Fallback,false,null)),false);
        var score = new BilanDuScore("galerie-score","Ketsui",null,"1CC","Ada",1286500,1104200,4,212,3,24400,
            2950000,1,754000,null,0,"published",4,"scoring_certifiable","Statistiques",[new("Bombes","2"),new("Vies perdues","1")]);
        foreach(var (id,verdict) in new[]{("published","published"),("held","held")})
            yield return new("world-result-"+id,"world-scoring","Bilan World Scoring · "+(id=="published"?"score classé":"score retenu"),
                Screen(result:WorldScoringEcrans.ComposerLeBilan(score with { Verdict=verdict,RangCertifie=id=="published"?4:null },Fallback)),false);

        var svc = new DefisPanelService(null!,null!,null!,null!,null!);
        foreach(var (id,kind) in new[]{("speedrun","speedrun_level"),("challenge","challenge_rule"),("training","training")})
        {
            var rule = Reglement.Lire(ExampleRule.Replace("$$KIND$$",kind,StringComparison.Ordinal));
            var launch = svc.ComposerLaPreparation(rule,"Metal Slug 3",null,false,"fr");
            yield return new("challenges-prep-"+id,"challenges","Préparation · "+id,Screen(launch:launch),false);
            if(id=="training") continue;
            var finish = new BilanDEpreuve(rule,"Metal Slug 3","Ada",null,IssueDuBilan.Classe,2510,4,2,2,2385,3,
                Classement:[new(1,"Sam",2385),new(2,"Ada",2510),new(3,"Kim",2790)],Ouverture:638000000000000000);
            yield return new("challenges-result-"+id,"challenges","Bilan · "+id,Screen(result:svc.ComposerLeBilan(finish,"fr")),false);
            if(id=="speedrun")
                yield return new("challenges-result-verification","challenges","Bilan · en vérification",
                    Screen(result:svc.ComposerLeBilan(finish with { Issue=IssueDuBilan.EnVerification,Rang=null,Classement=[] },"fr")),false);
        }
        var now=DateTime.UtcNow;
        var race = new MassRunService.SalleOuverte(17,"nes/super-mario-bros","1-1","debut",now.AddMinutes(3),180,12,3,now.AddMinutes(2));
        foreach(var waiting in new[]{false,true})
            yield return new("mass-run-prep-"+(waiting?"waiting":"connecting"),"challenges",
                waiting?"Mass Run · salle d’attente":"Mass Run · préparation", Screen(launch:svc.ComposerLeDepartMassRun(
                    race,"Super Mario Bros.",null,waiting,12,now)),false);
        var places = new MassRunCanal.LigneDeClassement[]{new(1,false,false,2390,0x4285EB,"Sam"),new(2,true,false,2460,0xE34B49,"Ada"),
            new(3,false,false,2511,0x9A72EF,"Kim")};
        var outcome=new BilanDeCourse(race,"Super Mario Bros.","Ada",null,IssueDeCourse.Arrive,2460,2,12,3,places,true);
        yield return new("mass-run-result-finished","challenges","Mass Run · arrivée",
            Screen(result:svc.ComposerLeBilanDeCourse(outcome)),false);
        yield return new("mass-run-result-out","challenges","Mass Survival · élimination",Screen(result:svc.ComposerLeBilanDeCourse(
            outcome with { Salle=race with { Mort="elimination" },Issue=IssueDeCourse.Elimine, Rang=9 })),false);
    }

    private const string ExampleRule = """

        {
          "schema": "nelfe.challenge.v2", "challenge_id": "metal-slug-3.galerie-m1", "version": 1, "ruleset": "ch-ms3-galerie-m1-v1",
          "order": 1, "kind": "$$KIND$$",
          "group": { "fr": "Mission 1", "en": "Mission 1" },
          "title": { "fr": "Mission 1", "en": "Mission 1" },
          "summary": { "fr": "Atteindre la fin de la mission", "en": "Finish the mission" },
          "game": { "system_id": "arcade", "rom_group": "metal-slug-3" },
          "mem_sha256": "0fb6762a946cb3844633b5e57ba15c0c08a1a37f34ad8d57bbdc2e744a514084",
          "start_policy": "canonical_state",
          "state": { "file": "arcade/metal-slug-3/galerie-m1.state", "name": "galerie-m1-fbneo", "sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
          "start": [ { "value": { "address": "0x10FDB6", "equals": "0x01" } },
                     { "value": { "address": "0x10040C", "equals": "0x01" } } ],
          "timing": { "official": "independent", "independent": {
            "start": { "event": { "action": "MOUNT_STATE", "address": "0x1002C1", "leaves": "0x00" },
                       "when": [ { "value": { "address": "0x10040C", "equals": "0x01" } } ] },
            "finish": { "event": { "action": "PROGRESSION_STAGE", "address": "0x10040C", "leaves": "0x01", "value": "0x02" } } } },
          "void": [],
          "ranking": { "direction": "lower_better", "metric": "frames" },
          "cores": [ "fbneo" ],
          "runtime": { "core_ram": { "base": "0x100000", "swap16": true }, "frame_rate": 59.185606 }
        }
        
        """;
}
