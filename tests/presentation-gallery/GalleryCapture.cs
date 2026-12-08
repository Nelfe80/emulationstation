using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using Microsoft.Extensions.Logging.Abstractions;
using RetroBat.Api.Infrastructure;
using RetroBat.Api.Leaderboard;
using static RetroBat.Api.Leaderboard.LeaderboardOverlayService;

internal static class GalleryCapture
{
    internal sealed record Entry(string Family, string Id, string Label, string Side, string Renderer,
        string? Path, string? Note);
    private static readonly Size Size = new(1280, 1024);

    internal static async Task Run(string rom, string evidence, Process es, string epoch, HttpClient http,
        LeaderboardOverlayService native, NativePresentationMessages messages, EsMenuStyle style,
        Func<string, Func<string[], bool>?, int, Task<EsPresentationEvent>> Event, Func<string, Task> Input)
    {
        var root = Directory.CreateDirectory(Path.Combine(evidence, "gallery")).FullName;
        var entries = new List<Entry>();
        var failures = new List<string>();
        var catalog = GalleryFixtures.Create(rom).ToList();
        catalog.AddRange(Launches(rom));
        if (catalog.Select(s => (s.Family,s.Id)).Distinct().Count() != catalog.Count)
            throw new InvalidDataException("Gallery cases have duplicate names");
        using var classic = new LeaderboardOverlayService(NullLogger<LeaderboardOverlayService>.Instance);
        void SaveManifest()
        {
            var target = Path.Combine(root, "manifest.json");
            File.WriteAllText(target + ".tmp", JsonSerializer.Serialize(new { width = Size.Width, height = Size.Height,
                theme = style.ThemeSet, captures = entries, failures }, new JsonSerializerOptions { WriteIndented = true }));
            File.Move(target + ".tmp", target, true);
        }

        async Task Save(string family, string id, string label, string side, string renderer, string? note = null)
        {
            var relative = $"{family}/{id}/{side}.png";
            var target = Path.Combine(root, relative);
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            // The capture is the composited physical screen. ES and WinForms have different window bounds.
            await Task.Delay(650);
            es.Refresh();
            var win = es.MainWindowHandle;
            var origin = new Point();
            if (win == IntPtr.Zero || !ProbeWindow.GetClientRect(win, out var rect) ||
                !ProbeWindow.ClientToScreen(win, ref origin) ||
                new Size(rect.Right-rect.Left,rect.Bottom-rect.Top) != Size || origin != Point.Empty ||
                new Size(GetSystemMetrics(0),GetSystemMetrics(1)) != Size)
                throw new InvalidDataException($"Window or screen is not 1280x1024 at (0,0): origin={origin}, screen={GetSystemMetrics(0)}x{GetSystemMetrics(1)}");
            using var frame = new Bitmap(Size.Width, Size.Height, PixelFormat.Format24bppRgb);
            using (var g = Graphics.FromImage(frame)) g.CopyFromScreen(Point.Empty, Point.Empty, Size);
            int ink = 0;
            for (int y = 8; y < Size.Height; y += 7)
                for (int x = 8; x < Size.Width; x += 7)
                {
                    var c = frame.GetPixel(x,y);
                    if (Math.Max(c.R, Math.Max(c.G,c.B)) > 100) ink++;
                }
            if (ink < 30) throw new InvalidDataException("Black frame: " + relative);
            frame.Save(target, ImageFormat.Png);
            entries.Add(new(family,id,label,side,renderer,relative,note));
            SaveManifest();
            Console.WriteLine("CAPTURE " + relative);
        }

        void Show(LeaderboardOverlayService service, object model)
        {
            switch (model)
            {
                case Contenu ranking: service.Ouvrir(style, ranking); break;
                case ContenuDefis challenges: service.OuvrirDefis(style, challenges); break;
                case ContenuMultiplayer multi: service.OuvrirMultiplayer(style, multi); break;
                default: throw new ArgumentOutOfRangeException(nameof(model));
            }
        }

        async Task CaptureClassic(GalleryCase sample)
        {
            Show(classic, sample.Model);
            try
            {
                await Wait(() => classic.Affiche && !classic.NativeOwnsInput &&
                    (classic.EstAuPremierPlan() || classic.PrendreLeFocus()), "WinForms failed to acquire " + sample.Id);
                await Save(sample.Family,sample.Id,sample.Label,"apiexpose","APIExpose WinForms");
            }
            finally { classic.Fermer(); }
        }

        async Task Attempt(string label, Func<Task> work)
        {
            try { await work(); }
            catch (Exception ex)
            {
                Console.WriteLine($"FAILED {label} {ex}");
                failures.Add(label + ": " + ex.Message);
                SaveManifest();
            }
        }

        async Task CaptureMessages()
        {
            // Low-power mode needs one real input to resume redrawing on the classic request.
            // Measure new light text in the actual popup region, not just an accepted HTTP response.
            var observations = new List<object>();
            foreach (var dialog in new[] { false,true })
            {
                var id = dialog ? "message" : "notification";
                var label = dialog ? "Message à acquitter" : "Notification";
                var message = dialog ? "Confirmer le retour au salon ?" : "La session est prête.";
                foreach (var isNative in new[]{true,false})
                {
                    var side = isNative ? "es-native" : "apiexpose";
                    await Attempt(id + "/" + side, async () =>
                    {
                        var bounds = (dialog,isNative) switch
                        {
                            (false,true) => Rectangle.FromLTRB(726,70,1250,196),
                            (false,false) => Rectangle.FromLTRB(525,22,755,86),
                            (true,true) => Rectangle.FromLTRB(156,447,1125,606),
                            _ => Rectangle.FromLTRB(413,438,860,617)
                        };
                        using var before = Region(bounds);
                        var elapsed = Stopwatch.StartNew();
                        EsPresentationEvent? instance=null;
                        if (isNative)
                        {
                            if (!await messages.TryShowAsync(dialog,message,default)) throw new IOException("Native message declined");
                            instance=await Event(dialog?"panel-opened":"overlay-opened",
                                a=>a[0].StartsWith(dialog?"message.":"notify."),15);
                        }
                        else
                        {
                            using var response=await http.PostAsync(dialog?"messagebox":"notify",new StringContent(message,Encoding.UTF8,"text/plain"));
                            response.EnsureSuccessStatusCode();
                            if (!dialog)
                            {
                                // Wake the frontend SDL loop with a harmless cursor motion.
                                GetCursorPos(out var pointer);
                                SetCursorPos(pointer.X == 0 ? 1 : pointer.X-1,pointer.Y);
                                SetCursorPos(pointer.X,pointer.Y);
                                // The fixture has one game. This wakes game-list rendering without changing selection.
                                await Input("down");
                            }
                        }
                        int NewText()
                        {
                            using var frame=Region(bounds);
                            return TextPixels(before,frame);
                        }
                        await Wait(()=>NewText()>=65, "Text never painted: "+id+"/"+side,28);
                        await Save("messages",id,label,side,isNative?"EmulationStation":"ES · commande classique d’APIExpose");
                        using var frame = new Bitmap(Path.Combine(root,"messages",id,side+".png"));
                        using var viewport=frame.Clone(bounds,PixelFormat.Format24bppRgb);
                        var pixels=TextPixels(before,viewport);
                        if (pixels<65) throw new InvalidDataException($"Saved image has no visible message ({pixels} samples).");
                        observations.Add(new {id,side,visibleTextSamples=pixels,waitMs=elapsed.ElapsedMilliseconds});
                        File.WriteAllText(Path.Combine(root,"message-visibility.json"),JsonSerializer.Serialize(observations));
                        if(dialog) await Input(isNative?"b":"a");
                        if(instance is not null) await Event(dialog?"panel-closed":"overlay-closed",a=>a[0]==instance.Args[0],18);
                        // Wait for the previous toast or dialog to leave the screen before the next one.
                        await Wait(()=>NewText()<20,"Message did not retire: "+id+"/"+side,35);
                        await Task.Delay(350);
                    });
                }
            }
        }
        bool targeted=Environment.GetEnvironmentVariable("GALLERY_MESSAGES_ONLY") == "1";

        if (!targeted) foreach (var sample in catalog)
        {
            if (!sample.Native)
            {
                entries.Add(new(sample.Family,sample.Id,sample.Label,"es-native","APIExpose WinForms",null,
                    "Cet état utilise la fenêtre APIExpose, y compris avec la présentation native activée."));
                continue;
            }
            await Attempt(sample.Id + "/es-native", async () =>
            {
                Show(native,sample.Model);
                try
                {
                    await Wait(() => native.NativeCurrentPanel != null && native.NativeOwnsInput, "ES did not acquire " + sample.Id);
                    await Event("panel-opened", null, 10);
                    await Save(sample.Family,sample.Id,sample.Label,"es-native","EmulationStation");
                }
                finally
                {
                    native.Fermer();
                    await Wait(() => !native.NativeOwnsInput, "ES did not release " + sample.Id, 28);
                }
            });
        }

        // Docked panel on the genuine Extended menu, with each side holding focus.
        var rankingCase = catalog.First(c => c.Native && c.Model is Contenu);
        await Attempt("extended", async () =>
        {
            ProbeWindow.keybd_event(0x0D, 0x1C, 0, UIntPtr.Zero);
            EsPresentationEvent menu;
            try { menu = await Event("game-options-opened", a => a.Length == 3 && EsReturnedGame.SamePath(a[1],rom), 10); }
            finally { ProbeWindow.keybd_event(0x0D,0x1C,2,UIntPtr.Zero); }
            try
            {
                Show(native,rankingCase.Model);
                await Wait(() => native.NativeCurrentPanel != null,"Missing dock");
                await Event("game-options-focus", a => a.SequenceEqual(new[] { menu.Sequence.ToString(),"menu" }),12);
                await Save("extended","menu","Options étendues · focus menu","es-native","EmulationStation");
                await Input("left");
                await Event("game-options-focus", a => a.SequenceEqual(new[] { menu.Sequence.ToString(),"panel" }),12);
                await Save("extended","panel","Options étendues · focus volet","es-native","EmulationStation");
            }
            finally { native.Fermer(); await Wait(() => !native.NativeOwnsInput,"Extended release",28); }
            try
            {
                var content=(Contenu)rankingCase.Model;
                Show(classic,content with { NousAvonsLaMain=false });
                // Opening the legacy left pane keeps focus with the Extended menu until explicitly requested.
                await Task.Delay(950);
                if (!classic.Affiche) throw new IOException("Classic dock absent");
                await Save("extended","menu","Options étendues · focus menu","apiexpose","ES + APIExpose WinForms");
                await Wait(() => classic.PrendreLeFocus() && classic.EstAuPremierPlan(),"Classic dock focus");
                classic.Montrer(content with { NousAvonsLaMain=true });
                await Save("extended","panel","Options étendues · focus volet","apiexpose","ES + APIExpose WinForms");
            }
            finally { classic.Fermer(); }
            await Task.Delay(400);
            await Input("b");
            await Event("game-options-closed",a => a[0] == menu.Sequence.ToString(),10);
        });

        if (targeted)
        {
            await CaptureMessages();
            SaveManifest();
            if (failures.Count > 0) throw new InvalidDataException(string.Join("\n",failures));
            return;
        }
        foreach (var sample in catalog) await Attempt(sample.Id + "/apiexpose", () => CaptureClassic(sample));
        await Task.Delay(350);
        await CaptureMessages();

        await Attempt("results", async () =>
        {
            using var response = await http.PostAsync("launch",new StringContent(rom));
            response.EnsureSuccessStatusCode();
            var launched = await Event("game-launching",a => a.Length>=2 && a[1]=="nes" && EsReturnedGame.SamePath(a[0],rom),30);
            await Wait(() => Process.GetProcessesByName("retroarch").Any(p => { p.Dispose(); return true; }),"Missing RA",35);
            byte[]? cartridge = null;
            await Attempt("adventure-capture-source", async () => { cartridge = await CaptureCartridge(); });
            using var stopped = new CancellationTokenSource();
            var quit = Task.Run(async () =>
            {
                using var udp = new UdpClient();
                var bytes = Encoding.ASCII.GetBytes("QUIT\n");
                while (!stopped.IsCancellationRequested)
                {
                    await udp.SendAsync(bytes,bytes.Length,"127.0.0.1",55481);
                    await Task.Delay(300);
                }
            });
            try { await Event("frontend-restored",a => a.Length==3 && a[0]==launched.Sequence.ToString(),45); }
            finally { stopped.Cancel(); await quit; }
            if (cartridge is not null) await Attempt("adventure-capture", async () =>
            {
                var adventure = catalog.First(c => c.Id == "adventure-my-adventures");
                var saved = ((ContenuMultiplayer)adventure.Model) with
                    { CleDeLaCapture="nes-pair-1280", CaptureDeLAventure=cartridge };
                var sample = new GalleryCase("adventure-capture","adventure","Mes aventures · capture du jeu de validation",saved,false);
                entries.Add(new(sample.Family,sample.Id,sample.Label,"es-native","APIExpose WinForms",null,
                    "La présence d’une capture de sauvegarde demande la fenêtre Windows."));
                await CaptureClassic(sample);
            });
            var result = new EcranDeFin("salon-galerie","coop","Résultats","Pair NES","02:42",null,
                [new(1,"Alex","",null,"A","1420","+12",true,1,"MVP",[]), new(2,"Sam","",null,"B","1400","+8",false,2,"",[])],
                null,"Partie terminée","Coopération",new("Résumé","Victoire","","Maintenir","Revanche","Quitter"),"a","b")
                { EsReturn = new(epoch,launched.Sequence,"nes",rom), NativeAction = _ => { } };
            var ranked = result with { Cle="duel-galerie", Type="combat", Badge="Versus classé",
                Joueurs=[new(1,"Alex","",null,"A","1720","+24",true,1,"MVP",[new("","Manches gagnées",3,1,true)]),
                         new(2,"Sam","",null,"B","1420","−24",false,2,"",[new("","Manches gagnées",1,.33,false)])],
                Jauge=new JaugeDeFin("Dégâts",[new(1,.71),new(2,.29)]), Note="Match classé terminé" };
            foreach (var (id,label,shown) in new[] {
                ("resultats","Résultats · coopération",result),
                ("confirmation-revanche","Confirmation de revanche",result with { ConfirmRematch=true }),
                ("resultats-versus-classe","Résultats · versus classé et partage des dégâts",ranked) })
            {
                var sample = new GalleryCase(id,"scenes",label,
                    ((ContenuMultiplayer)catalog.First(c => c.Model is ContenuMultiplayer).Model) with
                    { PleinEcran=true,Lancement=null, Fin=shown });
                Show(native,sample.Model);
                try
                {
                    await Event("scene-presented",null,18);
                    await Wait(() => native.ANousLaMain && native.NativeOwnsInput,"Missing results scene");
                    await Save(sample.Family,sample.Id,sample.Label,"es-native","EmulationStation");
                }
                finally { native.Fermer(); await Wait(() => !native.NativeOwnsInput,"Result release",28); }
                await CaptureClassic(sample);
            }
        });

        SaveManifest();
        if (failures.Count > 0) throw new InvalidDataException(string.Join("\n",failures));
    }

    private static IEnumerable<GalleryCase> Launches(string rom)
    {
        JoueurDeLancement Player(int seat,string name,EtatAuLancement state,string label,int ping,int bars) =>
            new(seat,name,"",null,"FR","","","","","","",state,label,ping,bars,DateTime.UtcNow);
        foreach (var type in new[]{"coop","combat"})
        {
            var launch = new EcranDeLancement("galerie-"+type,type,type=="coop" ? "CO-OP" : "VERSUS","Pair NES","NELFEPLAY","Synchronisation",null,
                [Player(1,"Alex",EtatAuLancement.Pret,"Prêt",28,4),Player(2,"Sam",EtatAuLancement.Synchronisation,"Connexion",84,2)],
                "","","","",["Connexion","Partie"],0,"À vous !",null,false,"Réessayer","Quitter","Maintenir","a","b");
            yield return new GalleryCase("lancement-"+type,"scenes","Lancement "+type,
                new ContenuMultiplayer(["Salon"],0,true,"","", "",null,[],-1,"","",[],PleinEcran:true,Lancement:launch) { NativeRom=rom },false);
        }
    }

    private static Bitmap Region(Rectangle area)
    {
        var image=new Bitmap(area.Width,area.Height,PixelFormat.Format24bppRgb);
        using var g=Graphics.FromImage(image);
        g.CopyFromScreen(area.Location,Point.Empty,area.Size);
        return image;
    }

    private static int TextPixels(Bitmap before, Bitmap now)
    {
        int count=0;
        for(int y=0;y<now.Height;y+=2) for(int x=0;x<now.Width;x+=2)
        {
            var a=before.GetPixel(x,y);
            var b=now.GetPixel(x,y);
            var light=Math.Min(b.R,Math.Min(b.G,b.B));
            if (light > 95 && Math.Max(b.R,Math.Max(b.G,b.B))-light<25 &&
                light-Math.Min(a.R,Math.Min(a.G,a.B))>35) count++;
        }
        return count;
    }

    [DllImport("user32.dll")] private static extern bool GetCursorPos(out Point p);
    [DllImport("user32.dll")] private static extern bool SetCursorPos(int x,int y);

    private static async Task<byte[]> CaptureCartridge()
    {
        var limit = Stopwatch.StartNew();
        while (limit.Elapsed.TotalSeconds < 16)
        {
            using var udp = new UdpClient();
            var command = Encoding.ASCII.GetBytes("GET_STATUS\n");
            await udp.SendAsync(command,command.Length,"127.0.0.1",55481);
            using var timeout = new CancellationTokenSource(500);
            try
            {
                var reply = await udp.ReceiveAsync(timeout.Token);
                if (Encoding.UTF8.GetString(reply.Buffer).Contains("PLAYING",StringComparison.OrdinalIgnoreCase))
                {
                    using var game = Process.GetProcessesByName("retroarch").FirstOrDefault();
                    var h = game?.MainWindowHandle ?? IntPtr.Zero;
                    var origin = new Point();
                    if (h != IntPtr.Zero && GetForegroundWindow() == h && ProbeWindow.ClientToScreen(h,ref origin)
                        && ProbeWindow.GetClientRect(h,out var r) && r.Right > 32 && r.Bottom > 32 &&
                        origin.X >= 0 && origin.Y >= 0 && origin.X + r.Right <= Size.Width && origin.Y + r.Bottom <= Size.Height)
                    {
                        using var bitmap = new Bitmap(r.Right,r.Bottom);
                        using (var g=Graphics.FromImage(bitmap)) g.CopyFromScreen(origin,Point.Empty,bitmap.Size);
                        using var bytes = new MemoryStream();
                        bitmap.Save(bytes,ImageFormat.Png);
                        return bytes.ToArray();
                    }
                }
            }
            catch (Exception ex) when (ex is OperationCanceledException or SocketException) { }
            await Task.Delay(200);
        }
        throw new IOException("RetroArch game client unavailable while the fixture was running.");
    }

    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();

    private static async Task Wait(Func<bool> ready,string error,int seconds=15)
    {
        var timer=Stopwatch.StartNew();
        while (timer.Elapsed.TotalSeconds < seconds)
        {
            if (ready()) return;
            await Task.Delay(125);
        }
        throw new TimeoutException(error);
    }
    [DllImport("user32.dll")] private static extern int GetSystemMetrics(int index);
}
