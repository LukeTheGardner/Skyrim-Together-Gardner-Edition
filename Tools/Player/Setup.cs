using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

namespace GardnerPlayer
{
    internal static class Setup
    {
        const string Old = "1.6.1170.0", Latest = "1.7.104.0";
        const string Marker = @"Game\FamilySkyrim-1.8.4.txt";
        const string Profile = @"Player\Profile";
        const string Settings = Profile + @"\Documents\My Games\Skyrim Special Edition";
        const string Local = Profile + @"\AppData\Local\Skyrim Special Edition";
        const string Header = "[General]\r\nSLocalSavePath=GardnerAlphaSaves\\\r\n";
        const string Plugins = "*SkyrimTogether.esp\r\n*SkyrimTogetherQuestPatches.esp\r\n";
        static readonly string Files = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Files");
        static readonly string[] Required = {
            @"Player\Client\SkyrimTogether.exe", @"Player\Client\TPProcess.exe", @"Player\Client\EarlyLoad.dll",
            @"Player\Client\libcef.dll", @"Player\Client\UI\index.html", @"Player\Client\UI\main.js",
            @"Server\SkyrimTogetherServer.exe", @"Server\STServer.dll",
            @"Game\Data\SkyrimTogether.esp", @"Game\Data\SkyrimTogetherQuestPatches.esp"
        };

        static void Need(bool ok, string message) { if (!ok) throw new IOException(message); }
        static string Join(params string[] paths) { return Path.Combine(paths); }
        static bool Same(string a, string b) { return String.Equals(a, b, StringComparison.OrdinalIgnoreCase); }
        static bool Inside(string path, string parent)
        {
            return !String.IsNullOrEmpty(parent) && (path.TrimEnd('\\') + "\\").StartsWith(
                parent.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase);
        }

        // A hydrated cloud file may have a reparse tag without redirecting its name.
        // Never follow junctions, symlinks or unfamiliar reparse points.
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        static extern SafeFileHandle CreateFile(string path, uint access, uint share, IntPtr security,
                                                uint mode, uint flags, IntPtr template);
        [DllImport("kernel32.dll")]
        static extern bool GetFileInformationByHandleEx(SafeFileHandle file, int kind, out long info, uint size);
        [DllImport("kernel32.dll")]
        static extern bool GetFileInformationByHandle(SafeFileHandle file, out FileInfoNative info);
        [StructLayout(LayoutKind.Explicit, Size = 52)]
        struct FileInfoNative { [FieldOffset(40)] public uint Links; }

        static bool CloudFile(string path)
        {
            using (var file = CreateFile(path, 0, 7, IntPtr.Zero, 3, 0x02200000, IntPtr.Zero))
            {
                long info;
                return !file.IsInvalid && GetFileInformationByHandleEx(file, 9, out info, 8) &&
                       ((uint)(info >> 32) & 0xffff0fffU) == 0x9000001aU;
            }
        }
        static void Plain(string path, bool input)
        {
            for (string p = path; p != null && p.Length > 3; p = Path.GetDirectoryName(p))
            {
                try
                {
                    if ((File.GetAttributes(p) & FileAttributes.ReparsePoint) != 0)
                        Need(input && CloudFile(p), "Use an unlinked local folder. Check " + p);
                }
                catch (FileNotFoundException) { }
                catch (DirectoryNotFoundException) { }
            }
        }
        static string Full(string path, bool input)
        {
            Need(!String.IsNullOrWhiteSpace(path) && Regex.IsMatch(path, @"^[a-zA-Z]:\\") &&
                 path.Length < 252 && path.IndexOf(':', 2) < 0, "Choose a short, full local Windows path.");
            string full = Path.GetFullPath(path).TrimEnd('\\');
            Need(full.Length > 3 && Same(full, path.TrimEnd('\\')), "Choose a folder below the drive root without . or ..");
            var drive = new DriveInfo(Path.GetPathRoot(full));
            Need(drive.DriveType == DriveType.Fixed || drive.DriveType == DriveType.Removable,
                 "Choose a local drive instead of a network share.");
            Plain(full, input);
            return full;
        }
        static FileStream Open(string path, bool librarySource = false)
        {
            Plain(path, true);
            Need(File.Exists(path), "Missing " + path + ". Check the selected game and extract the complete Gardner ZIP.");
            var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
            FileInfoNative info;
            // Vortex can deploy the original Address Library as a hard link.
            // Only this read-only input is allowed, with its digest checked before and after copying.
            if (GetFileInformationByHandle(file.SafeFileHandle, out info) && (info.Links == 1 || librarySource)) return file;
            file.Dispose();
            throw new IOException("Use a regular file, not a hard link. Check " + path);
        }
        static string Read(string path)
        {
            using (var file = Open(path))
            {
                Need(file.Length <= 1024 * 1024, "Unexpectedly large settings file at " + path);
                using (var reader = new StreamReader(file, Encoding.Default, true)) return reader.ReadToEnd();
            }
        }
        static string Hash(string path, bool librarySource = false)
        {
            using (var file = Open(path, librarySource))
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(file)).Replace("-", "").ToLowerInvariant();
        }
        static string Build()
        {
            string id = Read(Join(Files, "build.txt")).Trim();
            Need(Regex.IsMatch(id, "^[0-9a-fA-F]{40}$"), "Extract a complete ZIP with a valid Files\\build.txt.");
            return id;
        }
        internal static string Version(string gameExe)
        {
            gameExe = Full(gameExe, true);
            Need(Same(Path.GetFileName(gameExe), "SkyrimSE.exe") && File.Exists(gameExe),
                 "Select SkyrimSE.exe in your Skyrim Special Edition folder.");
            var v = FileVersionInfo.GetVersionInfo(gameExe);
            return new System.Version(v.FileMajorPart, v.FileMinorPart, v.FileBuildPart, v.FilePrivatePart).ToString();
        }
        static string Bin(string version) { return "versionlib-" + version.Replace('.', '-') + ".bin"; }
        static bool Matches(string path, string version, bool librarySource = false)
        {
            if ((version != Old && version != Latest) || !Same(Path.GetFileName(path), Bin(version))) return false;
            return Hash(path, librarySource) == (version == Old
                ? "c4093c569a3c83b26587f4b9ea4c55de9ae6e73b84a2af9fb3fbd30e2fe0d452"
                : "8aab3dd251d135b849bd983f86a4a205c920fa3e81f8e30c0e63ccfef9423842");
        }

        internal static string FindGame()
        {
            const string game = @"steamapps\common\Skyrim Special Edition\SkyrimSE.exe";
            var candidates = new List<string>();
            try
            {
                string installed = Registry.GetValue(
                    @"HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\Bethesda Softworks\Skyrim Special Edition",
                    "Installed Path", null) as string;
                if (!String.IsNullOrWhiteSpace(installed)) candidates.Add(Join(installed, "SkyrimSE.exe"));
                string steam = Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) as string;
                if (String.IsNullOrEmpty(steam)) steam = Join(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), "Steam");
                steam = Full(steam.Replace('/', '\\'), true);
                candidates.Add(Join(steam, game));
                string manifest = Join(steam, @"steamapps\libraryfolders.vdf");
                if (File.Exists(manifest))
                    foreach (Match match in Regex.Matches(Read(manifest), @"(?im)^\s*""path""\s*""([^""]+)"""))
                        candidates.Add(Join(match.Groups[1].Value.Replace(@"\\", @"\"), game));
            }
            catch (Exception) { /* Discovery is optional. The file picker stays available. */ }
            foreach (string path in candidates)
                try { string candidate = Full(path, true); if (File.Exists(candidate)) return candidate; }
                catch (Exception) { }
            return "";
        }
        static string SearchLibrary(string dir, string version, int depth)
        {
            try
            {
                dir = Full(dir, true);
                if (!Directory.Exists(dir)) return "";
                string candidate = Join(dir, Bin(version));
                if (File.Exists(candidate) && Matches(candidate, version, true)) return candidate;
                if (depth > 0)
                    foreach (string sub in Directory.EnumerateDirectories(dir))
                    {
                        string name = Path.GetFileName(sub);
                        if (!Regex.IsMatch(name, @"(?i)(address[ _-]*library|^SKSE$|^Plugins$|^Data$)")) continue;
                        string match = SearchLibrary(sub, version, depth - 1);
                        if (match.Length > 0) return match;
                    }
            }
            catch (Exception) { }
            return "";
        }
        internal static string FindLibrary(string gameExe)
        {
            try
            {
                string version = Version(gameExe);
                string candidate = SearchLibrary(Join(Path.GetDirectoryName(gameExe), @"Data\SKSE\Plugins"), version, 0);
                if (candidate.Length > 0) return candidate;
                return SearchLibrary(Join(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Downloads"), version, 4);
            }
            catch (Exception) { return ""; }
        }

        static string Destination(string basePath)
        {
            string path = Full(basePath, false);
            Need(!Regex.IsMatch(path + "\\", @"(?i)\\(steamapps|GardnerCD2|GardnerCD|GardnerAlpha|SkyrimFamily(-Players)?|Profiles\\GardnerEdition)\\"),
                 "Choose a new folder outside Steam and existing Gardner installations.");
            Need(Encoding.Default.GetByteCount(Join(path, @"GardnerCD2\Player")) <= 121 &&
                 Encoding.Default.GetString(Encoding.Default.GetBytes(path)) == path && !path.Contains(";"),
                 "Choose a shorter path that Skyrim can read, such as C:\\Games\\Gardner.");
            foreach (string key in new[] { "OneDrive", "OneDriveCommercial", "OneDriveConsumer" })
                Need(!Inside(path, Environment.GetEnvironmentVariable(key)), "Choose a local folder outside OneDrive.");
            return path;
        }
        internal static bool IsInstalled(string basePath)
        {
            try
            {
                string root = Join(Destination(basePath), "GardnerCD2");
                if (Read(Join(root, "build.txt")).Trim() != Build()) return false;
                string[] stamp = Read(Join(root, Marker)).Trim().Split(new[] { "\r\n", "\n" }, StringSplitOptions.None);
                string exe = Join(root, @"Game\SkyrimSE.exe");
                if (stamp.Length != 2 || stamp[0] != Version(exe) || stamp[1] != Hash(exe) ||
                    !Matches(Join(root, @"Game\Data\SKSE\Plugins", Bin(stamp[0])), stamp[0])) return false;
                foreach (string name in Required.Concat(new[] { Settings + @"\Skyrim.ini", Settings + @"\SkyrimCustom.ini",
                                                                  Local + @"\Plugins.txt" }))
                    using (var stream = Open(Join(root, name))) if (stream.Length == 0) return false;
                return true;
            }
            catch (Exception) { return false; }
        }

        sealed class Item
        {
            internal string Source, Target;
            internal long Size;
            internal DateTime Modified;
            internal bool LibrarySource;
        }
        sealed class Plan
        {
            internal string Base, Runtime, Revision, Defaults, Voices, ActivePlugins;
            internal long Bytes, Free;
            internal readonly Dictionary<string, Item> Items = new Dictionary<string, Item>(StringComparer.OrdinalIgnoreCase);
            internal void Add(string source, string target, bool librarySource = false)
            {
                Need(!Items.ContainsKey(target), "Duplicate file in the extracted ZIP at " + target);
                Need(Join(Base, "GardnerCD2", target).Length < 248, "Choose a shorter install path for " + target);
                using (var file = Open(source, librarySource))
                {
                    Need(file.Length > 0 || Same(Path.GetExtension(target), ".txt"), "Empty file at " + source);
                    Items.Add(target, new Item { Source = source, Target = target, Size = file.Length, LibrarySource = librarySource,
                                                Modified = File.GetLastWriteTimeUtc(source) });
                    Bytes += file.Length;
                }
            }
            internal void Folder(string source, string target)
            {
                Plain(source, true);
                Need(Directory.Exists(source), "Extract the complete Gardner ZIP. Missing " + source);
                foreach (string path in Directory.EnumerateFileSystemEntries(source))
                {
                    string dest = Join(target, Path.GetFileName(path));
                    if (Directory.Exists(path)) Folder(path, dest);
                    else Add(path, dest);
                }
            }
        }
        static string Space(long bytes) { return (bytes / 1073741824.0).ToString("0.0") + " GiB"; }
        static long RequiredBytes(Plan plan) { return plan.Bytes + 512L * 1024 * 1024; }
        static Plan Prepare(string gameExe, string library, string basePath)
        {
            string dest = Destination(basePath);
            if (File.Exists(dest) || (Directory.Exists(dest) && Directory.EnumerateFileSystemEntries(dest).Any()))
                throw new IOException(IsInstalled(dest) ? "This build is already installed here. Reopen Gardner to play."
                    : "That folder is in use or contains an earlier setup. Choose a new empty folder to keep its contents intact.");
            string runtime = Version(gameExe);
            Need(runtime == Old || runtime == Latest, "Skyrim " + runtime + " is unsupported. Choose a supported Skyrim SE installation.");
            string native = Join(Files, runtime == Old ? "1170" : "1704", "Client");
            Need(Directory.Exists(native), "This ZIP has no client for Skyrim " + runtime + ". Use a matching Gardner ZIP.");
            string game = Path.GetDirectoryName(gameExe);
            Need(!String.IsNullOrWhiteSpace(library), "Select the extracted Address Library file " + Bin(runtime));
            library = Full(library, true);
            foreach (string source in new[] { game, library, Files })
                Need(!Inside(dest, source) && !Inside(source, dest), "Choose an install folder separate from all source files.");
            Need(!Inside(game, Files) && !Inside(Files, game) && !Inside(library, Files),
                 "Keep the Gardner ZIP separate from your Skyrim and Address Library files.");
            Need(Matches(library, runtime, true), "Choose the original Address Library file " + Bin(runtime) + " for Skyrim " + runtime + ".");
            var p = new Plan { Base = dest, Runtime = runtime, Revision = Build() };
            p.Defaults = Read(Join(game, "Skyrim_Default.ini")).Replace("\r", "");
            Need(p.Defaults.StartsWith("[General]\n", StringComparison.OrdinalIgnoreCase) &&
                 p.Defaults.IndexOf("[General]", 1, StringComparison.OrdinalIgnoreCase) < 0 &&
                 p.Defaults.IndexOf("SLocalSavePath", StringComparison.OrdinalIgnoreCase) < 0,
                 "Select a stock Skyrim installation with an unmodified Skyrim_Default.ini.");
            var voice = Regex.Match(p.Defaults, @"(?i)Skyrim - (Voices_[a-z]{2}0)\.bsa");
            p.Voices = voice.Success ? voice.Groups[1].Value : "Voices_en0";
            bool hasResources = Read(Join(game, "Skyrim.ccc")).Split('\n').Any(x => Same(x.Trim(), "_ResourcePack.esl"));
            p.ActivePlugins = hasResources ? Plugins : "*_ResourcePack.esl\r\n" + Plugins;
            foreach (string file in new[] { "SkyrimSE.exe", "steam_api64.dll", "bink2w64.dll", "Skyrim_Default.ini", "Skyrim.ccc" })
                p.Add(Join(game, file), Join("Game", file));
            foreach (string file in new[] { "Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm",
                                            "_ResourcePack.esl", "_ResourcePack.bsa" })
                p.Add(Join(game, "Data", file), Join(@"Game\Data", file));
            foreach (string file in new[] { "MarketplaceTextures.bsa", @"Video\BGS_Logo.bik" })
                if (File.Exists(Join(game, "Data", file))) p.Add(Join(game, "Data", file), Join(@"Game\Data", file));
            foreach (string stem in new[] { "Animations", "Meshes0", "Meshes1", "Misc", "Sounds", "Interface", "Shaders", p.Voices }
                                     .Concat(Enumerable.Range(0, 9).Select(i => "Textures" + i)))
            {
                string file = "Skyrim - " + stem + ".bsa";
                p.Add(Join(game, "Data", file), Join(@"Game\Data", file));
            }
            p.Add(library, Join(@"Game\Data\SKSE\Plugins", Bin(runtime)), true);
            p.Folder(Join(Files, "Data"), @"Game\Data");
            p.Folder(Join(Files, "Client"), @"Player\Client");
            p.Folder(native, @"Player\Client");
            p.Folder(Join(Files, "Server"), "Server");
            foreach (string file in Required) Need(p.Items.ContainsKey(file), "Incomplete ZIP. Missing " + file);
            p.Free = new DriveInfo(Path.GetPathRoot(dest)).AvailableFreeSpace;
            Need(p.Free >= RequiredBytes(p), "Choose a drive with " + Space(RequiredBytes(p)) + " free. This drive has " + Space(p.Free) + ".");
            return p;
        }
        internal static string Inspect(string gameExe, string library, string basePath)
        {
            Plan plan = Prepare(gameExe, library, basePath);
            return String.Format("Skyrim {0} · {1} required · {2} free\r\nSeparate game copy and a new save profile.",
                                 plan.Runtime, Space(RequiredBytes(plan)), Space(plan.Free));
        }

        static void Make(string path)
        {
            Plain(path, false);
            Directory.CreateDirectory(path);
            Plain(path, false);
        }
        static void Write(string root, string name, string value)
        {
            string path = Join(root, name);
            Make(Path.GetDirectoryName(path));
            using (var stream = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                byte[] bytes = Encoding.Default.GetBytes(value);
                stream.Write(bytes, 0, bytes.Length);
            }
        }
        static void CreateProfile(string root, Plan p)
        {
            foreach (string dir in new[] { Profile + @"\AppData\Roaming", Profile + @"\Temp", Settings + @"\SKSE",
                                           Settings + @"\Logs", Settings + @"\GardnerAlphaSaves" }) Make(Join(root, dir));
            Write(root, Settings + @"\Skyrim.ini", Header + p.Defaults.Substring("[General]\n".Length).Replace("\n", "\r\n"));
            Write(root, Settings + @"\SkyrimCustom.ini", Header);
            Write(root, Settings + @"\SkyrimPrefs.ini", "[Display]\r\nbFull Screen=0\r\nbBorderless=0\r\niSize W=1280\r\niSize H=720\r\n" +
                  "iVSyncPresentInterval=1\r\n[MAIN]\r\nbSaveOnPause=0\r\nbSaveOnTravel=0\r\nbSaveOnWait=0\r\nbSaveOnRest=0\r\n");
            Write(root, Local + @"\Plugins.txt", p.ActivePlugins);
            Write(root, Marker, p.Runtime + "\r\n" + Hash(Join(root, @"Game\SkyrimSE.exe")) + "\r\n");
            Write(root, "build.txt", p.Revision + "\r\n");
        }
        internal static void Install(string gameExe, string library, string basePath, Action<int, string> progress)
        {
            if (progress == null) progress = delegate { };
            progress(0, "Checking files and space");
            var p = Prepare(gameExe, library, basePath);
            Make(p.Base);
            string temp = Join(p.Base, "tmp-" + Guid.NewGuid().ToString("N").Substring(0, 8));
            Need(!Directory.EnumerateFileSystemEntries(p.Base).Any(), "The destination changed. Choose an empty folder.");
            Make(temp);
            var buffer = new byte[4 * 1024 * 1024];
            long done = 0;
            int previous = -1;
            try
            {
                foreach (Item item in p.Items.Values)
                {
                    string path = Join(temp, item.Target);
                    Make(Path.GetDirectoryName(path));
                    using (var src = Open(item.Source, item.LibrarySource))
                    using (var dst = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                    {
                        Need(src.Length == item.Size && File.GetLastWriteTimeUtc(item.Source) == item.Modified,
                             "Source changed. Close any installers and try again.");
                        int n;
                        while ((n = src.Read(buffer, 0, buffer.Length)) > 0)
                        {
                            dst.Write(buffer, 0, n);
                            done += n;
                            int value = (int)(done * 98 / p.Bytes);
                            if (value != previous) progress(previous = value, "Copying " + Path.GetFileName(item.Target));
                        }
                        Need(dst.Length == item.Size, "Incomplete copy of " + item.Target);
                    }
                }
                progress(99, "Creating your private save folder");
                CreateProfile(temp, p);
                Need(Build() == p.Revision && Version(Join(temp, @"Game\SkyrimSE.exe")) == p.Runtime &&
                     Matches(Join(temp, @"Game\Data\SKSE\Plugins", Bin(p.Runtime)), p.Runtime),
                     "Source files changed during setup. Extract a fresh ZIP.");
                Plain(temp, false);
                Directory.Move(temp, Join(p.Base, "GardnerCD2"));
            }
            catch (Exception e)
            {
                throw new IOException(e.Message + "\r\nSetup stopped. The partial copy is in " + temp +
                                      ". Choose a new empty folder for the next attempt.", e);
            }
            progress(100, "Ready to play");
        }
    }
}
