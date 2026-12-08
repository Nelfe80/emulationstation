using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Reflection;
using System.Runtime.ExceptionServices;
using System.Text.Json;
using System.Windows.Forms;
using Microsoft.Extensions.Logging.Abstractions;
using QRCoder;
using RetroBat.Api.Infrastructure;
using RetroBat.Api.Leaderboard;
using RetroBat.Api.Media;
using RetroBat.Api.Netplay;
using RetroBat.Api.Replay.Input;
using RetroBat.Api.Replay.Models;
using RetroBat.Api.Replay.Overlay;
using RetroBat.Api.Replay.Playback;
using RetroBat.Api.Replay.Social;
using RetroBat.Domain.Models;

internal static class GalleryOverlays
{
    internal static void Background(string png)
    {
        var screen = Screen.PrimaryScreen ?? throw new IOException("Missing Windows display");
        using var ra = Process.GetProcessesByName("retroarch").FirstOrDefault() ?? throw new IOException("RetroArch is not running");
        ra.Refresh();
        if (ra.MainWindowHandle == IntPtr.Zero || !ProbeWindow.GetClientRect(ra.MainWindowHandle, out var client) ||
            new Size(client.Right-client.Left, client.Bottom-client.Top) != new Size(1280,1024))
            throw new IOException("RetroArch does not have a 1280x1024 client window");
        using var capture = Desktop(screen);
        Directory.CreateDirectory(Path.GetDirectoryName(png)!);
        capture.Save(png, ImageFormat.Png);
    }

    internal static void Run(string evidence, string rom)
    {
        Exception? error = null;
        var thread = new Thread(() =>
        {
            try { CaptureAll(evidence, rom); }
            catch (Exception e) { error = e; }
        });
        thread.SetApartmentState(ApartmentState.STA);
        thread.Start();
        thread.Join();
        if (error != null) ExceptionDispatchInfo.Capture(error).Throw();
    }

    // These are the actual child windows created by the release services. Supply a
    // deterministic session and clock to their constructors without changing production code.
    private static Form ProductionForm(Type service, string name, params object?[] args)
    {
        var type = service.GetNestedType(name, BindingFlags.NonPublic) ?? throw new MissingMemberException(service.Name, name);
        return (Form)Activator.CreateInstance(type, args)!;
    }

    private static void Pump(int milliseconds)
    {
        var t = Stopwatch.StartNew();
        while (t.ElapsedMilliseconds < milliseconds)
        {
            Application.DoEvents();
            Thread.Sleep(15);
        }
    }

    private static Bitmap Desktop(Screen screen)
    {
        if (screen.Bounds.Size != new Size(1280, 1024)) throw new InvalidDataException("Expected physical 1280x1024: " + screen.Bounds);
        var image = new Bitmap(1280, 1024, PixelFormat.Format24bppRgb);
        using var g = Graphics.FromImage(image);
        g.CopyFromScreen(screen.Bounds.Location, Point.Empty, image.Size, CopyPixelOperation.SourceCopy);
        return image;
    }

    private static void CaptureAll(string evidence, string rom)
    {
        var destination = Path.Combine(evidence, "gallery", "game-overlays");
        Directory.CreateDirectory(destination);
        var screen = Screen.PrimaryScreen ?? throw new IOException("No Windows display");
        if (!Process.GetProcessesByName("retroarch").Any()) throw new IOException("RetroArch is not running");
        if (EsMenuStyle.Lire().ThemeSet != "es-theme-carbon") throw new IOException("Carbon is not active");
        var log = new List<object>();
        var errors = new List<string>();
        void Case(string id, string label, Action<Action<Form,string>> create)
        {
            Pump(450);
            using var before = Desktop(screen);
            try
            {
                var saved = 0;
                create((form, variant) =>
                {
                    Pump(750);
                    if (!form.Visible || !form.Bounds.IntersectsWith(screen.Bounds))
                        throw new InvalidDataException("Production form is not visible: " + id);
                    using var capture = Desktop(screen);
                    var rect = Rectangle.Intersect(form.Bounds, screen.Bounds);
                    int differences = 0;
                    for (int y = rect.Top + 2; y < rect.Bottom - 2; y += 4)
                    for (int x = rect.Left + 2; x < rect.Right - 2; x += 4)
                    {
                        var a = before.GetPixel(x - screen.Bounds.X, y - screen.Bounds.Y);
                        var b = capture.GetPixel(x - screen.Bounds.X, y - screen.Bounds.Y);
                        if (Math.Abs(a.R-b.R) + Math.Abs(a.G-b.G) + Math.Abs(a.B-b.B) > 90) differences++;
                    }
                    if (differences < 16) throw new InvalidDataException("No visible foreground change: " + id + " " + differences);
                    var name = id + variant;
                    var folder = Path.Combine(destination,name);
                    Directory.CreateDirectory(folder);
                    capture.Save(Path.Combine(folder,"shared.png"),ImageFormat.Png);
                    log.Add(new { id=name, family="game-overlays", label, engine="APIExpose over RetroArch", width=1280, height=1024, differingSamples=differences, type=form.GetType().FullName });
                    saved++;
                });
                if (saved == 0) throw new InvalidDataException("Missing frame");
            }
            catch (Exception ex)
            {
                var error = ex.GetBaseException().Message;
                log.Add(new { id, family="game-overlays", label, error });
                errors.Add(id + ": " + error);
            }
            File.WriteAllText(Path.Combine(destination,"coverage.json"),JsonSerializer.Serialize(log));
        }
        var skin = NelfePlayThemeViews.Get("ingame-warning");
        if (skin == NelfePlayViewStyle.Empty) throw new IOException("Missing installed Carbon module");
        Case("warning","Avertissement de classement", take =>
        {
            using var form = new EsBanniereForm();
            form.Presenter("World Scoring","Cette partie ne sera pas classée","Réglage de difficulté modifié.",null,alerte:true,appearance:skin);
            take(form,"");
            form.Masquer();
        });
        foreach (var final in new[]{ false,true })
        {
            Case(final?"challenge-result":"challenge-announce",final?"Résultat du défi":"Annonce du défi et inscription",take =>
            {
                using var form = new ChallengeAnnounceOverlayService.AnnounceForm(() => screen, () => {}, "fr");
                using var generator = new QRCodeGenerator();
                using var code = generator.CreateQrCode("NelfePlay-Windows-Test", QRCodeGenerator.ECCLevel.M);
                using var qr = new PngByteQRCode(code);
                if (final) form.Configure("Pair NES","Premier niveau","",null,null,null,null,"#1","Temps 00:42",NelfePlayThemeViews.Get("challenge-result"));
                else form.Configure("Pair NES","Terminer le premier niveau","Une vie",DateTime.UtcNow.AddMinutes(2),null,null,qr.GetGraphic(5),appearance:NelfePlayThemeViews.Get("challenge-announce"));
                form.PositionCentered(screen);
                form.Show();
                take(form,"");
            });
        }
        Case("toast","Notification Windows du module",take =>
        {
            var notice = new ToastNotification { Type="info", Title="NelfePlay", Message="Le salon est prêt.", DurationMs=10000 };
            using var form=ProductionForm(typeof(ToastOverlayService),"ToastForm",notice,0.95,NullLogger<ToastOverlayService>.Instance);
            var place=typeof(ToastOverlayService).GetMethod("ComputeToastLocation",BindingFlags.Static|BindingFlags.NonPublic)!
                .Invoke(null,new object[]{screen.WorkingArea,form.Size,notice.Position,0});
            form.GetType().GetMethod("SetTargetLocation")!.Invoke(form,new[]{place});
            form.Show();
            form.GetType().GetMethod("ForceVisibleOnTop")!.Invoke(form,null);
            form.GetType().GetMethod("Play")!.Invoke(form,new object[]{notice.Animation});
            take(form,"");
        });
        Case("challenge-hud","Objectif de score en partie",take =>
        {
            using var model = new ChallengeHudService(new SimpleEventBus(), NullLogger<ChallengeHudService>.Instance);
            model.Armer([new(1,"Ada",31400,"Lille","FR","Arcade",true,null,"",false),new(2,"Sam",27800,"Lyon","FR","Arcade",true,null,"",false)],EsMenuStyle.Lire());
            using var form=ProductionForm(typeof(ChallengeHudService),"Cartouche",model,screen.Bounds);
            _ = form.Handle;
            form.GetType().GetMethod("Paraitre")!.Invoke(form,null);
            take(form,"");
        });
        foreach (var center in new[] { false,true })
        {
            Case(center?"live-contest-center":"live-contest-corner",center?"Live Contest · décompte central":"Live Contest · annonce en coin",take =>
            {
                using var form=ProductionForm(typeof(LiveContestOverlayService),"OverlayForm");
                form.GetType().GetMethod("Present")!.Invoke(form,new object?[]{ "LIVE CONTEST",center?"3":"Inscriptions ouvertes","Défi du premier niveau",15000,center });
                take(form,"");
            });
        }
        using var sprites = new ReplayReactionSprites(NullLogger.Instance);
        if (!sprites.Ok) throw new IOException("Missing Reacts sprites");
        Func<ReplayPlaybackService.StateSnapshot> playback=() => new("replay","playing","gallery",1920,0,7200,7560,false,null,60,"test",new("Pair NES","NES","08/12/2026","Ada",31400,1,true));
        Func<string,IReadOnlyList<ReplayReaction>> marks= r => [new(r,"hype",2,1600,0,"fr",false),new(r,"love",2,4500,0,"fr",false)];
        Case("replay-timeline","Lecture du replay",take =>
        {
            using var form=ProductionForm(typeof(ReplayOverlayService),"ReplayOverlayForm",playback,marks,sprites,NullLogger.Instance,null,null);
            take(form,"");
            ReplayOverlayService.BasculerReduite();
            try { take(form,"-compact"); } finally { ReplayOverlayService.BasculerReduite(); }
        });
        Case("reacts","Reacts · légende, charge et réaction",take =>
        {
            var charging=false;
            Func<ReplayReactionService.ChargeSnapshot> charge=()=>new(charging,"hype",2,0.65,false,0);
            Func<ReplayReactionService.Availability> avail=()=>new(3,5,true,1);
            Func<bool> live=()=>false;
            Func<long,int,LiveCrowdModel.Instantane> crowd=(_,_)=>new([],0,[],[],false);
            Action<int> capacity=_=>{};
            Func<string,string?> sheet=_=>null;
            Action<string> used=_=>{};
            Func<string,SocialSummary?> summary=_=>null;
            Func<string> locale=()=>"fr";
            using var form=ProductionForm(typeof(ReplayReactionHudService),"HudForm",charge,sprites,playback,avail,live,crowd,capacity,sheet,used,summary,marks,locale);
            take(form,"-legend");
            charging=true;
            take(form,"-charge");
            charging=false;
            form.GetType().GetMethod("AddReaction")!.Invoke(form,new object[]{"hype",3,false});
            take(form,"-burst");
        });
        if (errors.Count>0) throw new InvalidDataException(string.Join(" | ",errors));
    }
}
