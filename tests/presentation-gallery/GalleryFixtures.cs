using RetroBat.Api.Leaderboard;
using RetroBat.Api.Multiplayer;
using RetroBat.Api.Speedrun;
using static RetroBat.Api.Leaderboard.LeaderboardOverlayService;
using View = RetroBat.Api.Leaderboard.LeaderboardPanelModel.Vue;

internal sealed record GalleryCase(string Id, string Family, string Label, object Model, bool Native = true);

internal static class GalleryFixtures
{
    private static readonly Aide[] Browse = [new("dpad_leftright", "Onglet"), new("dpad_updown", "Choisir"), new("b", "Retour")];
    private static readonly string[] Handles = ["Ada", "Sam", "Kim", "Lou", "Jo", "Tao"];

    internal static IEnumerable<GalleryCase> Create(string rom) =>
        Ranking(rom).Concat(Multiplayer(rom)).Concat(Adventure(rom)).Concat(Challenges(rom));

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
        [new("Ada","FR","E34B49",true,true,true,MultiplayerPanelService.Barres(24),"Prête","HÔTE", Place:1),
         new("Sam","CH","4285EB",false,false,true,MultiplayerPanelService.Barres(72),"Prêt", Place:2),
         new("Kim","BE","9A72EF",false,false,true,MultiplayerPanelService.Barres(118),"En attente", Place:3),
         new("Lou","CA","E6AA4A",false,false,true,MultiplayerPanelService.Barres(174),"Prête", Place:4)];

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
}
