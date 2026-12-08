using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Net.Sockets;
using System.Net.Http.Json;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using RetroBat.Domain.Services;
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
        var widths = new List<object>();
        var fallbacks = new List<object>();
        var fallbackOnly = Environment.GetEnvironmentVariable("GALLERY_FALLBACK_ONLY") == "1";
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
            // Retain the actual display even if an assertion fails, to permit inspection after CI.
            frame.Save(target, ImageFormat.Png);
            if (family=="extended" && side=="es-native")
            {
                var expected = Size.Width * (native.NativeCurrentPanel?.WidthPercent ?? 50) / 100;
                var (blue,red) = HeaderPixels(frame,expected);
                if (blue<8 || red>5 || (id=="menu") == native.ANousLaMain)
                    throw new InvalidDataException($"Extended dock does not match {id}: blue={blue}, red={red}, panelOwnsFocus={native.ANousLaMain}");
                widths.Add(new {family,id,side,requestedWidth=expected,blueTabRows=blue,redLogoSamples=red,panelOwnsFocus=native.ANousLaMain});
                File.WriteAllText(Path.Combine(root,"panel-geometry.json"), JsonSerializer.Serialize(widths));
            }
            if (id is "world-world" or "multiplayer-friends" or "challenges-mass-run-open")
            {
                var measured = side == "es-native" ? LeftPanelWidth(frame) : ForegroundClientWidth();
                if (measured < Size.Width / 3 || measured >= Size.Width)
                    throw new InvalidDataException($"Panel geometry not located on {family}/{id}/{side}: {measured}");
                var (blueTabRows,redLogoSamples) = HeaderPixels(frame,measured);
                widths.Add(new {family,id,side,measuredPixels=measured, screenWidth=Size.Width,blueTabRows,redLogoSamples,
                    requestedWidthPercent=side=="es-native"?native.NativeCurrentPanel?.WidthPercent:null,
                    method=side=="es-native"?"rendered left panel edge":"Win32 foreground client"});
                File.WriteAllText(Path.Combine(root,"panel-geometry.json"), JsonSerializer.Serialize(widths));
                if (id=="world-world" && side=="es-native" && (blueTabRows < 8 || redLogoSamples > 5))
                    throw new InvalidDataException($"Carbon tab/opaque header missing: blue rows={blueTabRows}, red logo samples={redLogoSamples}");
                if (side=="es-native")
                {
                    var view = JsonSerializer.SerializeToElement(native.NativeCurrentPanel!.View);
                    File.WriteAllText(Path.Combine(root,id+"-es-model.json"),view.GetRawText());
                    var visuals = VisualNodes(view).ToArray();
                    bool Has(string name, string value) => visuals.Any(v => v.TryGetProperty(name, out var member) && member.ToString()==value);
                    bool valid = id switch
                    {
                        "world-world" => Has("kind","ranked") && Has("icon","trophy") && visuals.Any(v =>
                            v.TryGetProperty("verified",out var seal) && seal.ValueKind==JsonValueKind.True && v.TryGetProperty("trend",out _)),
                        "multiplayer-friends" => visuals.Any(v => v.TryGetProperty("kind",out var k) && k.GetString()=="identity" &&
                            v.TryGetProperty("value",out var value) && value.GetString()=="72 ms" &&
                            v.TryGetProperty("signal",out var bars) && bars.GetInt32()==3),
                        _ => Has("kind","metrics") && visuals.Any(v => v.TryGetProperty("fields",out var fields) && fields.ToString().Contains("01:42"))
                    };
                    if (!valid) throw new InvalidDataException("Missing rich visual data in " + id);
                }
            }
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

        async Task CaptureFallback(GalleryCase sample)
        {
            // Use the configured native service. Let production code choose the renderer for this model.
            Show(native, sample.Model);
            try
            {
                await Wait(() => native.Affiche && !native.NativeOwnsInput && native.NativeCurrentPanel is null &&
                    (native.EstAuPremierPlan() || native.PrendreLeFocus()),
                    "Native-enabled service did not present a Windows fallback for " + sample.Id);
                var window = GetForegroundWindow();
                GetWindowThreadProcessId(window,out var owner);
                if (window==IntPtr.Zero || owner!=Environment.ProcessId || !native.EstAuPremierPlan() ||
                    !ProbeWindow.GetClientRect(window,out var rect) || rect.Right<=rect.Left || rect.Bottom<=rect.Top)
                    throw new InvalidDataException("Cannot identify the foreground APIExpose window for " + sample.Id);
                await Save(sample.Family,sample.Id,sample.Label,"es-native","APIExpose WinForms · repli en mode ES natif",
                    "Avec le mode ES natif activé, APIExpose présente cet état dans sa fenêtre Windows.");
                if (GetForegroundWindow()!=window || !native.EstAuPremierPlan() || native.NativeOwnsInput || native.NativeCurrentPanel!=null)
                    throw new InvalidDataException("Renderer changed during the Windows capture of " + sample.Id);
                fallbacks.Add(new {sample.Family,sample.Id,side="es-native",nativeEnabled=true,nativeOwnsInput=false,
                    renderer="APIExpose WinForms",foregroundHwnd=window.ToInt64(),foregroundPid=owner,
                    clientWidth=rect.Right-rect.Left, clientHeight=rect.Bottom-rect.Top});
                File.WriteAllText(Path.Combine(root,"fallback-windows.json"),JsonSerializer.Serialize(fallbacks));
            }
            finally
            {
                native.Fermer();
                await Wait(() => !native.Affiche && !native.NativeOwnsInput && !native.EstAuPremierPlan(),
                    "Windows fallback did not release " + sample.Id,28);
            }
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
                        var config = new ApiExposeOptions();
                        config.EsController.Enabled = true;
                        config.EsController.Backend = "keyboard";
                        config.EsController.NativePresentation.Enabled = isNative;
                        if (NativePresentationPolicy.Allows(config, "world-scoring") != isNative)
                            throw new InvalidDataException("The requested native mode is not enabled for this pass.");
                        var monitor = new Options(config);
                        var runtime = new ApiExposeRuntimeOptionsService(monitor, new EsSettingsStore(), NullLogger<ApiExposeRuntimeOptionsService>.Instance);
                        var nativeMessages = new NativePresentationMessages(new EsNativePresentationClient(),monitor,new Lifetime(),NullLogger<NativePresentationMessages>.Instance);
                        using var services = new ServiceCollection().AddSingleton(runtime).AddSingleton(new EsNotifyDeduplicationService())
                            .AddSingleton(nativeMessages).AddSingleton<ILogger<EmulationStationNotificationService>>(NullLogger<EmulationStationNotificationService>.Instance)
                            .BuildServiceProvider();
                        var notifications = ActivatorUtilities.CreateInstance<EmulationStationNotificationService>(services);
                        var bounds = dialog ? Rectangle.FromLTRB(413,438,860,617) : Rectangle.FromLTRB(525,22,755,86);
                        using var before = Region(bounds);
                        var elapsed = Stopwatch.StartNew();
                        var journal = await http.GetFromJsonAsync<JsonElement>("events");
                        var cursor = journal.GetProperty("latest").GetUInt64();
                        if (dialog) await notifications.MessageBoxAsync(message);
                        else
                        {
                            await notifications.NotifyAsync(message);
                            GetCursorPos(out var pointer);
                            SetCursorPos(pointer.X == 0 ? 1 : pointer.X-1,pointer.Y);
                            SetCursorPos(pointer.X,pointer.Y);
                            await Input("down");
                        }
                        int NewText()
                        {
                            using var frame=Region(bounds);
                            return TextPixels(before,frame);
                        }
                        await Wait(()=>NewText()>=65, "Standard ES message did not appear: "+id+"/"+side,28);
                        await Save("messages",id,label,side,dialog?"ES · messagebox":"ES · notify");
                        using var frame = new Bitmap(Path.Combine(root,"messages",id,side+".png"));
                        using var viewport=frame.Clone(bounds,PixelFormat.Format24bppRgb);
                        var pixels=TextPixels(before,viewport);
                        var events = await http.GetFromJsonAsync<JsonElement>($"events?epoch={epoch}&after={cursor}");
                        var opened = events.GetProperty("events").EnumerateArray().Any(r =>
                            (r.GetProperty("event").GetString() is "panel-opened" or "overlay-opened") &&
                            r.GetProperty("args").EnumerateArray().Any(a =>
                                a.GetString()?.StartsWith("notify.") == true || a.GetString()?.StartsWith("message.") == true));
                        if (pixels < 65 || opened || nativeMessages.OwnsInput)
                            throw new InvalidDataException($"Unexpected ES route/appearance: {id}, samples={pixels}, customInstance={opened}.");
                        observations.Add(new {id,side,route=dialog?"/messagebox":"/notify",visibleTextSamples=pixels,waitMs=elapsed.ElapsedMilliseconds});
                        File.WriteAllText(Path.Combine(root,"message-visibility.json"),JsonSerializer.Serialize(observations));
                        if (dialog) await Input("a");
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
                await Attempt(sample.Id + "/fallback", () => CaptureFallback(sample));
                continue;
            }
            if (fallbackOnly) continue;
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
                // The focus event is published before the next physical frame. Wake ES from
                // low-power rendering without changing the menu selection, then inspect the dock.
                await Input("down");
                await Task.Delay(160);
                await Input("up");
                var expectedWidth = Size.Width * (native.NativeCurrentPanel?.WidthPercent ?? 50) / 100;
                await Wait(() =>
                {
                    using var header = Region(new Rectangle(0,0,Size.Width,150));
                    var (blue,red) = HeaderPixels(header,expectedWidth);
                    return blue>=8 && red<=5 && !native.ANousLaMain;
                }, "ES dock was not visible while Extended retained focus",14);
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
        if (!fallbackOnly)
        {
            foreach (var sample in catalog) await Attempt(sample.Id + "/apiexpose", () => CaptureClassic(sample));
            await Task.Delay(350);
            await CaptureMessages();
        }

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
                await CaptureFallback(sample);
                if (!fallbackOnly) await CaptureClassic(sample);
            });
            if (fallbackOnly) return;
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

        if (fallbacks.Count != catalog.Count(s => !s.Native)+1)
            failures.Add($"Windows fallback coverage: {fallbacks.Count}/{catalog.Count(s => !s.Native)+1}");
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

    private static IEnumerable<JsonElement> VisualNodes(JsonElement node)
    {
        if (node.ValueKind==JsonValueKind.Object)
        {
            foreach(var property in node.EnumerateObject())
            {
                if (property.Name=="visual") yield return property.Value;
                else foreach(var child in VisualNodes(property.Value)) yield return child;
            }
        }
        else if (node.ValueKind==JsonValueKind.Array)
            foreach(var item in node.EnumerateArray())
                foreach(var child in VisualNodes(item)) yield return child;
    }

    private static (int blueTabRows, int redLogoSamples) HeaderPixels(Bitmap image,int width)
    {
        // The test game sits behind the pane and its NES logo is bright red. The blue Carbon
        // palette draws only neutral title ink and the blue selector inside this header.
        var red=0;
        for (int y=0; y<80; y+=2)
        for (int x=width/2; x<width-2; x+=2)
        {
            var c=image.GetPixel(x,y);
            if (c.R-c.G>12 && c.R-c.B>12) red++;
        }
        var rows=0;
        for(int y=32; y<150; y++)
        {
            var blue=0;
            for(int x=0; x<width; x+=2)
            {
                var c=image.GetPixel(x,y);
                if (c.B-c.R>70 && c.G-c.R>18) blue++;
            }
            // A full-width separator or a 1-2 px underline is not a filled active tab.
            if (blue>=24 && blue<width*.4) rows++;
        }
        return (rows,red);
    }

    private static int LeftPanelWidth(Bitmap image)
    {
        // On the lower half of the stock Carbon view the opaque panel meets the blue ES backdrop.
        // Use multiple scanlines so selected rows, labels, and separators cannot determine the result.
        var widths = new List<int>();
        for (int y = image.Height * 50 / 100; y < image.Height * 81 / 100; y += 14)
        {
            var paper = image.GetPixel(4,y);
            int mismatch=0;
            for (int x=image.Width/3; x<image.Width; x++)
            {
                var c=image.GetPixel(x,y);
                var difference=Math.Abs(c.R-paper.R)+Math.Abs(c.G-paper.G)+Math.Abs(c.B-paper.B);
                mismatch = difference>24 ? mismatch+1 : 0;
                if (mismatch==12) { widths.Add(x-11); break; }
            }
        }
        return widths.Count==0 ? 0 : widths.Order().ElementAt(widths.Count/2);
    }

    private static int ForegroundClientWidth()
    {
        var h=GetForegroundWindow();
        if (h==IntPtr.Zero || !ProbeWindow.GetClientRect(h,out var rect)) return 0;
        GetWindowThreadProcessId(h,out var owner);
        return owner==Environment.ProcessId ? rect.Right-rect.Left : 0;
    }

    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr window, out int processId);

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
