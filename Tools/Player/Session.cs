using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;

namespace GardnerPlayer
{
    internal sealed class Session : IDisposable
    {
        private const int Port = 10578;
        private const string InvitePrefix = "CD2100";
        private const string ClientExe = "SkyrimTogether.exe";
        private const string RunnerExe = "SkyrimTogetherServer.exe";
        private readonly object gate = new object();
        private readonly string basePath, root, home, game;
        private Process client, server;
        private string serverWork;
        private FileStream serverOwner;
        private bool disposed;
        private volatile bool playing, hosting;
        private volatile string status = "Ready";

        internal Session(string basePath)
        {
            this.basePath = Path.GetFullPath(basePath);
            root = Path.Combine(this.basePath, "GardnerCD2");
            home = Path.Combine(root, "Player");
            game = Path.Combine(root, "Game");
        }

        // The UI can poll during setup without waiting for the worker's process lock.
        internal bool IsPlaying { get { return playing; } }
        internal bool IsHosting { get { return hosting; } }
        internal string Status { get { return status; } }

        private static bool PrivateAddress(string text)
        {
            IPAddress ip;
            if (String.IsNullOrEmpty(text) || text.Length > 15 || !IPAddress.TryParse(text, out ip) ||
                ip.AddressFamily != AddressFamily.InterNetwork || ip.ToString() != text) return false;
            byte[] b = ip.GetAddressBytes();
            return b[3] != 255 && b[3] != 0 && (b[0] == 10 || (b[0] == 172 && b[1] >= 16 && b[1] <= 31)
                || (b[0] == 192 && b[1] == 168));
        }

        internal static string LocalAddress()
        {
            string fallback = "";
            try
            {
                foreach (var adapter in NetworkInterface.GetAllNetworkInterfaces())
                {
                    if (adapter.OperationalStatus != OperationalStatus.Up ||
                        adapter.NetworkInterfaceType == NetworkInterfaceType.Loopback ||
                        adapter.NetworkInterfaceType == NetworkInterfaceType.Tunnel) continue;
                    var props = adapter.GetIPProperties();
                    foreach (var entry in props.UnicastAddresses)
                    {
                        string ip = entry.Address.ToString();
                        if (!PrivateAddress(ip)) continue;
                        if (props.GatewayAddresses.Any(g => g.Address.AddressFamily == AddressFamily.InterNetwork &&
                            !g.Address.Equals(IPAddress.Any))) return ip;
                        if (fallback.Length == 0) fallback = ip;
                    }
                }
            }
            catch (NetworkInformationException) { /* An adapter can disappear during enumeration. */ }
            return fallback;
        }

        internal static string NewInvite(string address)
        {
            address = (address ?? "").Trim();
            if (!PrivateAddress(address))
                throw new ArgumentException("Enter this PC's private IPv4 address, without a port.");
            var bytes = new byte[16];
            using (var rng = RandomNumberGenerator.Create()) rng.GetBytes(bytes);
            return InvitePrefix + "|" + address + "|" + BitConverter.ToString(bytes).Replace("-", "").ToLowerInvariant();
        }

        private static bool Hex(string value, int length)
        {
            return value.Length == length && value.All(c => (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
        }

        private static string[] ParseInvite(string invite)
        {
            string[] parts = invite == null || invite.Length > 80 ? new string[0] : invite.Trim().Split('|');
            if (parts.Length != 3 || parts[0] != InvitePrefix || !PrivateAddress(parts[1]) || !Hex(parts[2], 32))
                throw new ArgumentException("Use a complete CD v2.10.0 invite from a host on your private network.");
            return parts;
        }

        private static void CheckDesktop()
        {
            int desktop;
            using (var me = Process.GetCurrentProcess()) desktop = me.SessionId;
            foreach (var name in new[] { "SkyrimSE", "SkyrimSELauncher", "SkyrimTogether", "skse64_loader", "steam" })
            {
                var processes = Process.GetProcessesByName(name);
                try
                {
                    bool running = processes.Any(p => !p.HasExited && p.SessionId == desktop);
                    if (name == "steam")
                    {
                        if (!running) throw new InvalidOperationException(
                            "Open Steam in Offline Mode on this desktop, then try again.");
                    }
                    else if (running) throw new InvalidOperationException(
                        "Close Skyrim and its launcher before starting another game.");
                }
                finally { foreach (var process in processes) process.Dispose(); }
            }
        }

        private ProcessStartInfo ClientInfo(string stamp)
        {
            string bin = Path.Combine(home, "Client");
            string profile = Path.Combine(home, "Profile");
            var info = new ProcessStartInfo(Path.Combine(bin, ClientExe),
                "--exePath \"" + Path.Combine(game, "SkyrimSE.exe") + "\"")
                { WorkingDirectory = bin, UseShellExecute = false };
            var env = info.EnvironmentVariables;
            foreach (var key in env.Keys.Cast<string>().ToArray())
                if (key.StartsWith("GARDNER_", StringComparison.OrdinalIgnoreCase) ||
                    key.StartsWith("OneDrive", StringComparison.OrdinalIgnoreCase)) env.Remove(key);
            env.Remove("SteamAppId");
            env.Remove("SteamGameId");
            env["GARDNER_ALPHA_BUILD"] = stamp;
            env["GARDNER_PLAYER_HOME"] = home;
            env["GARDNER_PLAYER_GAME"] = game;
            env["USERPROFILE"] = profile;
            env["LOCALAPPDATA"] = Path.Combine(profile, @"AppData\Local");
            env["APPDATA"] = Path.Combine(profile, @"AppData\Roaming");
            env["TEMP"] = env["TMP"] = Path.Combine(profile, "Temp");
            env["PATH"] = bin + ";" + Environment.SystemDirectory + ";" +
                Environment.GetFolderPath(Environment.SpecialFolder.Windows);
            return info;
        }

        private ProcessStartInfo ServerInfo(string args)
        {
            var info = new ProcessStartInfo(Path.Combine(root, "Server", RunnerExe), args)
                { WorkingDirectory = serverWork, UseShellExecute = false, CreateNoWindow = true };
            var env = info.EnvironmentVariables;
            env.Clear();
            foreach (var key in new[] { "SYSTEMROOT", "WINDIR", "COMSPEC", "NUMBER_OF_PROCESSORS" })
                env[key] = Environment.GetEnvironmentVariable(key);
            env["TEMP"] = env["TMP"] = serverWork;
            env["PATH"] = Environment.SystemDirectory;
            return info;
        }

        // Do not put the key in a command line, INI, log or the launcher's own environment.
        private static Process Launch(ProcessStartInfo info, string role, string[] invite)
        {
            var env = info.EnvironmentVariables;
            if (role != "solo")
            {
                env["GARDNER_SESSION_MODE"] = role;
                env["GARDNER_SESSION_KEY"] = invite[2];
                if (role == "join") env["GARDNER_SESSION_HOST"] = invite[1];
            }
            try { return Process.Start(info); }
            finally { env.Remove("GARDNER_SESSION_KEY"); }
        }

        private static void Configure(string path)
        {
            var settings = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) {
                { "GameServer:uPort", "10578" }, { "GameServer:uMaxPlayerCount", "3" },
                { "GameServer:sPassword", "" }, { "GameServer:sAdminPassword", "" },
                { "LiveServices:bAnnounceServer", "false" }, { "Gardner:uLabLifetimeSeconds", "0" },
                { "Gardner:bSeparateWorlds", "true" }, { "Gardner:bSharePartyQuests", "true" },
                { "Gameplay:bAutoPartyJoin", "false" }, { "Gameplay:bSyncPlayerHomes", "false" },
                { "Gameplay:bEnableXpSync", "false" }, { "general:bConsole", "false" }
            };
            string[] lines = File.ReadAllLines(path);
            string section = "";
            var changed = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            for (int i = 0; i < lines.Length; ++i)
            {
                string line = lines[i].Trim();
                if (line.StartsWith("[") && line.EndsWith("]"))
                    section = line.Substring(1, line.Length - 2);
                int split = line.IndexOf('=');
                if (split < 1) continue;
                string key = line.Substring(0, split).Trim();
                string full = section + ":" + key;
                string value;
                if (!settings.TryGetValue(full, out value)) continue;
                if (!changed.Add(full)) throw new InvalidDataException("Duplicate server setting. Check the server build.");
                lines[i] = key + "=" + value;
            }
            if (changed.Count != settings.Count)
                throw new InvalidDataException("The server generated an incompatible configuration. Check the server build.");
            File.WriteAllLines(path, lines, new UTF8Encoding(false));
        }

        private static IPEndPoint[] Listeners()
        {
            return IPGlobalProperties.GetIPGlobalProperties().GetActiveUdpListeners().Where(ep => ep.Port == Port).ToArray();
        }

        private void StartServer(string[] invite)
        {
            if (Listeners().Length != 0)
                throw new InvalidOperationException("UDP 10578 is busy. Close the previous host session first.");
            string dir = Path.Combine(root, "Server");
            serverWork = Path.Combine(dir, "Session-" + Guid.NewGuid().ToString("N"));
            if ((File.GetAttributes(dir) & FileAttributes.ReparsePoint) != 0 || Directory.Exists(serverWork) ||
                (Directory.CreateDirectory(serverWork).Attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Choose an unlinked local server folder.");
            using (var generator = Process.Start(ServerInfo("--generate-config")))
            {
                if (!generator.WaitForExit(12000) || generator.ExitCode != 0)
                    throw new InvalidOperationException("Server setup failed. Check that the runner and STServer.dll match.");
            }
            Configure(Path.Combine(serverWork, "config", "STServer.ini"));
            // Windows removes this file even if Gardner exits before it can call StopServer.
            serverOwner = new FileStream(Path.Combine(serverWork, "gardner.owner"), FileMode.CreateNew,
                FileAccess.Write, FileShare.Read | FileShare.Delete, 1, FileOptions.DeleteOnClose);
            var info = ServerInfo("");
            info.EnvironmentVariables["GARDNER_MANAGED_SERVER"] = "1";
            server = Launch(info, "host", invite);
            var elapsed = Stopwatch.StartNew();
            while (elapsed.ElapsedMilliseconds < 10000 && !server.WaitForExit(100))
            {
                var endpoints = Listeners();
                if (endpoints.Length == 0) continue;
                if (endpoints.Length != 1 || !endpoints[0].Address.Equals(IPAddress.Any) || server.WaitForExit(200)) break;
                hosting = true;
                server.Exited += ServerExited;
                server.EnableRaisingEvents = true;
                return;
            }
            throw new InvalidOperationException("The private server could not start. Check UDP 10578 and the session's STServerOut.log.");
        }

        internal void Start(string role, string invite)
        {
            lock (gate)
            {
                if (disposed) throw new ObjectDisposedException("Session");
                if (client != null || server != null) throw new InvalidOperationException("Close this session first.");
                if (role != "solo" && role != "host" && role != "join") throw new ArgumentException("Select Solo, Host or Join.");
                string[] parts = role == "solo" ? null : ParseInvite(invite);
                status = "Checking the game and Steam";
                try
                {
                    if (!Setup.IsInstalled(basePath)) throw new InvalidOperationException("Run setup before starting the game.");
                    string revision = File.ReadAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Files", "build.txt")).Trim().ToLowerInvariant();
                    if (!Hex(revision, 40)) throw new InvalidDataException("Missing build ID. Use the complete player kit.");
                    CheckDesktop();
                    if (role == "host")
                    {
                        status = "Starting the private server";
                        StartServer(parts);
                    }
                    status = "Opening Skyrim";
                    client = Launch(ClientInfo("gardner-lab-" + revision), role, parts);
                    playing = true;
                    status = role == "solo" ? "Playing solo" : role == "host"
                        ? "Hosting. Load your character and choose Connect with F2."
                        : "Load your character and choose Connect with F2.";
                    client.Exited += ClientExited;
                    client.EnableRaisingEvents = true;
                }
                catch
                {
                    if (StopServer())
                        status = "Could not start the game";
                    throw;
                }
            }
        }

        private void ClientExited(object sender, EventArgs args)
        {
            lock (gate)
            {
                if (client != sender) return;
                int code = client.ExitCode;
                client.Dispose();
                client = null;
                if (StopServer())
                    status = code == 0 ? "Game closed" : "Game exited with code " + code + ". Check Player\\Client\\logs\\tp_client.log.";
                playing = false;
            }
        }

        private void ServerExited(object sender, EventArgs args)
        {
            lock (gate)
            {
                if (server != sender) return;
                server.Dispose();
                server = null;
                ReleaseServerOwner();
                hosting = false;
                status = "The server closed. Save and quit Skyrim before hosting again.";
            }
        }

        private void ReleaseServerOwner()
        {
            if (serverOwner == null) return;
            serverOwner.Dispose();
            serverOwner = null;
        }

        internal bool StopServer()
        {
            lock (gate)
            {
                if (server == null)
                {
                    ReleaseServerOwner();
                    return true;
                }
                var child = server;
                server = null;
                child.Exited -= ServerExited;
                hosting = false;
                using (serverOwner)
                using (child)
                {
                    serverOwner = null;
                    if (!child.HasExited)
                    {
                        string marker = Path.Combine(serverWork, "gardner.stop");
                        try
                        {
                            using (File.Open(marker, FileMode.CreateNew, FileAccess.Write, FileShare.Read)) { }
                        }
                        catch (IOException) { /* A marker may already exist. */ }
                        catch (UnauthorizedAccessException) { /* Fall back to the owned process handle. */ }
                        // Allow the server to stop gracefully before using the fallback.
                        if (!child.WaitForExit(10000))
                        {
                            // Only this session's owned server can reach the timeout fallback.
                            try { child.Kill(); }
                            catch (InvalidOperationException) { /* It exited during the timeout. */ }
                            catch (System.ComponentModel.Win32Exception) { /* Check for exit below. */ }
                            if (!child.WaitForExit(2000))
                            {
                                status = "Server shutdown could not be confirmed. Check UDP 10578 before hosting again.";
                                return false;
                            }
                        }
                    }
                }
                status = "Server stopped";
                return true;
            }
        }

        public void Dispose()
        {
            lock (gate)
            {
                if (disposed) return;
                disposed = true;
                StopServer();
                if (client != null)
                {
                    client.Exited -= ClientExited;
                    client.Dispose();
                    client = null;
                }
                playing = false;
            }
        }
    }
}
