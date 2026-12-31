using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.Win32;
using Forms = System.Windows.Forms;

[assembly: AssemblyTitle("Skyrim Together - Gardner Edition")]
[assembly: AssemblyProduct("Gardner CD")]
[assembly: AssemblyVersion("2.10.0.0")]

namespace GardnerPlayer
{
    internal sealed class Panel
    {
        const string InstallFolder = "CD-2.10.0";
        readonly Window window;
        readonly TextBox game, library, location;
        readonly TextBlock status;
        readonly Button launch, install, copy;
        readonly ProgressBar progress;
        readonly DispatcherTimer timer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };
        readonly DispatcherTimer delay = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(500) };
        readonly string storage = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Skyrim Together Gardner");
        string pointer, home, mode, activeInvite, previousStatus;
        bool busy, running;
        int edit;
        Session session;

        T Element<T>(string id) where T : class { return (T)window.FindName(id); }
        Button Button(string name) { return Element<Button>(name); }
        void Show(string name, bool visible)
        {
            Element<UIElement>(name).Visibility = visible ? Visibility.Visible : Visibility.Collapsed;
        }
        void Note(string text, bool error = false)
        {
            status.Foreground = error ? Brushes.LightSalmon : Brushes.AliceBlue;
            status.Text = text;
        }
        void Failure(Exception ex)
        {
            Note(ex.Message, true);
        }
        internal Panel(Window view)
        {
            window = view;
            window.MaxHeight = SystemParameters.WorkArea.Height;
            game = Element<TextBox>("Game");
            library = Element<TextBox>("Library");
            location = Element<TextBox>("Location");
            status = Element<TextBlock>("Status");
            launch = Button("Launch");
            install = Button("Install");
            copy = Button("CopyInvite");
            progress = Element<ProgressBar>("Progress");
            pointer = Path.Combine(storage, "location-2100.txt");
            home = Path.Combine(storage, InstallFolder);
            try
            {
                if (File.Exists(pointer)) {
                    string previous = File.ReadAllText(pointer).Trim();
                    if (Setup.IsInstalled(previous)) home = previous;
                }
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            location.Text = home;
            Button("PickGame").Click += delegate { Pick(game, "Skyrim Special Edition|SkyrimSE.exe"); };
            Button("PickLibrary").Click += delegate { Pick(library, "Address Library|versionlib-*.bin"); };
            Button("PickFolder").Click += delegate {
                using (var dialog = new Forms.FolderBrowserDialog { Description = "Select a drive or folder. Gardner will use a separate " + InstallFolder + " folder inside it." })
                {
                    if (dialog.ShowDialog() == Forms.DialogResult.OK)
                        location.Text = Path.Combine(dialog.SelectedPath, InstallFolder);
                }
            };
            Element<Hyperlink>("GetLibrary").Click += delegate {
                Open("https://www.nexusmods.com/skyrimspecialedition/mods/32444?tab=files");
            };
            Element<Hyperlink>("ShowSaves").Click += delegate {
                Open(Path.Combine(home, @"GardnerCD2\Player\Profile\Documents\My Games\Skyrim Special Edition\GardnerAlphaSaves"));
            };
            install.Click += delegate { BeginInstall(); };
            Button("Solo").Click += delegate { Choose("solo"); };
            Button("Host").Click += delegate { Choose("host"); };
            Button("Join").Click += delegate { Choose("join"); };
            launch.Click += delegate { Start(); };
            copy.Click += delegate {
                try
                {
                    if (!session.IsHosting || String.IsNullOrEmpty(activeInvite)) return;
                    Clipboard.SetText(activeInvite);
                    Note("Invite copied. Send it privately to your friends. It expires with this server.");
                }
                catch (Exception ex) { Failure(ex); }
            };
            timer.Tick += delegate { RefreshGame(); };
            window.Closing += delegate(object sender, System.ComponentModel.CancelEventArgs args) {
                if (busy || (session != null && session.IsPlaying)) {
                    args.Cancel = true;
                    Note(busy ? "Please wait until the current step finishes." : "Close Skyrim first so Gardner can end your session.");
                }
            };
            window.Closed += delegate {
                timer.Stop();
                delay.Stop();
                if (session != null) session.Dispose();
            };
            if (Setup.IsInstalled(home)) { Ready(); return; }
            Note("Looking for your Steam installation of Skyrim Special Edition…");
            install.IsEnabled = false;
            window.Loaded += delegate { Detect(); };
        }
        void Open(string path)
        {
            try { Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }); }
            catch (Exception ex) { Failure(ex); }
        }
        void Pick(TextBox field, string filter)
        {
            var dlg = new OpenFileDialog { Filter = filter, CheckFileExists = true, RestoreDirectory = true };
            if (dlg.ShowDialog(window) == true) field.Text = dlg.FileName;
        }
        async void Detect()
        {
            try
            {
                if (game.Text.Length == 0) {
                    string detected = await Task.Run(() => Setup.FindGame());
                    if (game.Text.Length == 0) game.Text = detected ?? "";
                }
            }
            catch (Exception) { Note("Browse to SkyrimSE.exe in your Steam game folder."); }
            delay.Tick += delegate { delay.Stop(); Review(); };
            game.TextChanged += delegate { library.Clear(); Changed(); };
            library.TextChanged += delegate { Changed(); };
            location.TextChanged += delegate { Changed(); };
            Changed();
        }
        void Changed()
        {
            edit++;
            install.IsEnabled = false;
            delay.Stop();
            delay.Start();
        }
        async void Review()
        {
            int ticket = edit;
            string exe = game.Text.Trim(), bin = library.Text.Trim(), path = location.Text.Trim();
            TextBlock space = Element<TextBlock>("Space");
            space.Text = "Choose a local drive with enough space for a separate copy of Skyrim.";
            try
            {
                if (Setup.IsInstalled(path)) {
                    install.Content = "Use this installation";
                    install.IsEnabled = true;
                    Note("Gardner is already installed here.");
                    return;
                }
                install.Content = "_Install Gardner";
                if (!File.Exists(exe)) { Note("Browse to SkyrimSE.exe in the Steam game folder."); return; }
                string version = Setup.Version(exe);
                if (version != "1.6.1170.0" && version != "1.7.104.0") {
                    Note("Found Skyrim " + version + ". Choose Steam 1.6.1170 or 1.7.104.", true);
                    return;
                }
                string wanted = "versionlib-" + version.Replace('.', '-') + ".bin";
                Element<Run>("LibraryHint").Text = " and select " + wanted + ".";
                if (bin.Length == 0)
                {
                    Note("Looking for the matching Address Library…");
                    string found = await Task.Run(() => Setup.FindLibrary(exe));
                    if (ticket != edit) return;
                    if (!String.IsNullOrEmpty(found)) { library.Text = found; return; }
                    Note("Extract the Address Library download and browse to " + wanted + ".");
                    return;
                }
                Note("Checking your files and free space…");
                string summary = await Task.Run(() => Setup.Inspect(exe, bin, path));
                if (ticket != edit) return;
                space.Text = summary;
                Note("Ready. Close Skyrim and any mod managers before installing.");
                install.IsEnabled = true;
            }
            catch (Exception ex) { if (ticket == edit) Failure(ex); }
        }
        async void BeginInstall()
        {
            if (busy) return;
            busy = true;
            string exe = game.Text.Trim(), bin = library.Text.Trim();
            home = location.Text.Trim();
            try
            {
                Element<StackPanel>("SetupPage").IsEnabled = false;
                if (!Setup.IsInstalled(home))
                {
                    Show("Progress", true);
                    Note("Preparing your co-op installation…");
                    await Task.Run(() => Setup.Install(exe, bin, home, (percent, text) =>
                        window.Dispatcher.Invoke(new Action(() => { progress.Value = percent; Note(text); }))));
                }
                if (!Setup.IsInstalled(home)) throw new IOException("Setup did not finish. Check the folder and try again.");
                Ready();
                Directory.CreateDirectory(storage);
                File.WriteAllText(pointer, home);
            }
            catch (Exception ex) { Failure(ex); }
            finally
            {
                Element<StackPanel>("SetupPage").IsEnabled = true;
                Show("Progress", false);
                busy = false;
            }
        }
        void Ready()
        {
            session = new Session(home);
            Show("SetupPage", false);
            Show("PlayPage", true);
            Choose("solo");
            timer.Start();
        }
        void Choose(string role)
        {
            mode = role;
            bool host = role == "host", join = role == "join";
            foreach (string key in new [] { "Solo", "Host", "Join" }) {
                Button(key).Style = key.ToLowerInvariant() == role
                    ? (Style)window.FindResource("Primary") : (Style)window.FindResource(typeof(Button));
            }
            Show("HostFields", host);
            Show("JoinFields", join);
            Show("CopyInvite", false);
            Element<PasswordBox>("Invitation").Clear();
            if (host) Element<TextBox>("Address").Text = Session.LocalAddress();
            Element<TextBlock>("RoleTitle").Text = host ? "Invite up to two friends" : join ? "Join a friend" : "Start your adventure";
            Element<TextBlock>("RoleHint").Text = host
                ? "No time limit. Closing Skyrim ends the session. Share your invite privately."
                : join ? "Use the same build and private network as your host. Paste the full CD2100 invite below."
                : "Start a new character or load a co-op save without opening a server.";
            launch.Content = host ? "_Copy invite and host" : join ? "_Join and start Skyrim" : "_Start Skyrim";
            Note(host ? "Hosting opens UDP 10578 on all IPv4 interfaces. Use a trusted private network." : "Ready to play.");
        }
        void GameControls(bool enabled)
        {
            foreach (string key in new [] { "Solo", "Host", "Join", "Launch", "Address", "Invitation" })
                Element<Control>(key).IsEnabled = enabled;
        }
        async void Start()
        {
            if (busy || running) return;
            busy = true;
            GameControls(false);
            try
            {
                activeInvite = mode == "host" ? Session.NewInvite(Element<TextBox>("Address").Text.Trim())
                    : mode == "join" ? Element<PasswordBox>("Invitation").Password.Trim() : "";
                Element<PasswordBox>("Invitation").Clear();
                Note(mode == "host" ? "Starting the server and game…" : "Starting Skyrim…");
                await Task.Run(() => session.Start(mode, activeInvite));
                running = true;
                previousStatus = null;
                if (mode == "host" && session.IsHosting)
                {
                    try { Clipboard.SetText(activeInvite); }
                    catch (System.Runtime.InteropServices.COMException) { /* The Copy button remains available. */ }
                }
            }
            catch (Exception ex) { activeInvite = null; GameControls(true); Failure(ex); }
            finally { busy = false; }
            RefreshGame();
        }
        void RefreshGame()
        {
            if (busy || !running) return;
            try
            {
                running = session.IsPlaying;
                Show("CopyInvite", running && session.IsHosting);
                if (!running) {
                    activeInvite = null;
                    GameControls(true);
                }
                string message = session.Status;
                if (message != previousStatus) { Note(message); previousStatus = message; }
            }
            catch (Exception ex) { Failure(ex); }
        }
    }
    internal static class Program
    {
        [STAThread]
        internal static void Main()
        {
            try
            {
                bool first;
                using (var guard = new Mutex(true, @"Local\GardnerEditionPlayer2100", out first))
                {
                    if (!first) { MessageBox.Show("Gardner is already open.", "Gardner Edition"); return; }
                    var app = new Application();
                    using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Window.xaml"))
                    {
                        var window = (Window)XamlReader.Load(stream);
                        new Panel(window);
                        app.Run(window);
                    }
                }
            }
            catch (Exception ex) { MessageBox.Show(ex.GetBaseException().Message, "Gardner Edition"); }
        }
    }
}
