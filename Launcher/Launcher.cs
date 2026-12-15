using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.Win32;

internal static class Launcher
{
    private const uint ProcessCreateThread = 0x0002;
    private const uint ProcessQueryInformation = 0x0400;
    private const uint ProcessVmOperation = 0x0008;
    private const uint ProcessVmWrite = 0x0020;
    private const uint ProcessVmRead = 0x0010;
    private const uint MemCommit = 0x1000, MemReserve = 0x2000, MemRelease = 0x8000, PageReadWrite = 0x04;
    private const uint WaitObject0 = 0, WaitTimeout = 0x102;

    private static void ReportError(Exception error, Window owner = null)
    {
        string logPath;
        try
        {
            string logDir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),
                                         "NexusWC3", "logs");
            Directory.CreateDirectory(logDir);
            logPath = Path.Combine(logDir, "NexusLauncher.log");
            File.AppendAllText(logPath,
                DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " | " + error + Environment.NewLine + Environment.NewLine,
                Encoding.UTF8);
        }
        catch (Exception logError)
        {
            logPath = "Documents\\NexusWC3\\logs\\NexusLauncher.log (could not write: " + logError.Message + ")";
        }
        string message = "Error: " + error.GetType().Name + ": " + error.Message +
                         "\n\nPlease read the log from " + logPath + ".";
        if (owner == null) MessageBox.Show(message, "Nexus error", MessageBoxButton.OK, MessageBoxImage.Error);
        else MessageBox.Show(owner, message, "Nexus error", MessageBoxButton.OK, MessageBoxImage.Error);
    }

    [DllImport("kernel32", CharSet = CharSet.Unicode)]
    private static extern int GetPrivateProfileInt(string section, string key, int fallback, string path);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern IntPtr OpenProcess(uint access, bool inherit, int processId);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern IntPtr VirtualAllocEx(IntPtr process, IntPtr address, UIntPtr size, uint type, uint protect);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern bool VirtualFreeEx(IntPtr process, IntPtr address, UIntPtr size, uint type);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern bool WriteProcessMemory(IntPtr process, IntPtr address, byte[] data, int size, out IntPtr written);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] private static extern IntPtr GetModuleHandle(string module);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern IntPtr GetProcAddress(IntPtr module, string name);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern IntPtr CreateRemoteThread(IntPtr process, IntPtr attributes, uint stackSize, IntPtr start, IntPtr parameter, uint flags, IntPtr threadId);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern uint WaitForSingleObject(IntPtr handle, uint milliseconds);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern bool GetExitCodeThread(IntPtr thread, out uint exitCode);
    [DllImport("kernel32.dll", SetLastError = true)] private static extern bool CloseHandle(IntPtr handle);

    private static Color ColorOf(string hex) { return (Color)ColorConverter.ConvertFromString(hex); }

    private static void ApplyMenuTheme(Window window)
    {
        string prefs = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),
                                    "NexusWC3", "settings", "Nexus.ini");
        bool dark = GetPrivateProfileInt("ui", "dark_mode", 1, prefs) != 0;
        if (dark) return;
        window.Resources["Ink"] = new SolidColorBrush(ColorOf("#111111"));
        window.Resources["Muted"] = new SolidColorBrush(ColorOf("#595959"));
        window.Resources["Canvas"] = new SolidColorBrush(ColorOf("#FFFFFF"));
        window.Resources["Panel"] = new SolidColorBrush(ColorOf("#F4F4F4"));
        window.Resources["Line"] = new SolidColorBrush(ColorOf("#DADADA"));
        window.Resources["Edge"] = new SolidColorBrush(ColorOf("#969696"));
        window.Resources["Inverse"] = new SolidColorBrush(ColorOf("#FFFFFF"));
    }

    private static bool IsRunning(string path)
    {
        bool running = false;
        foreach (Process process in Process.GetProcessesByName("war3"))
        {
            using (process)
            {
                try
                {
                    if (path == null) running = true;
                    else
                    {
                        ProcessModule module = process.MainModule;
                        string processPath = module == null ? null : module.FileName;
                        running |= string.IsNullOrEmpty(processPath) || string.Equals(processPath, path, StringComparison.OrdinalIgnoreCase);
                    }
                }
                catch (InvalidOperationException) { }
                catch (Win32Exception e) { running |= e.NativeErrorCode == 5; }
                catch (NullReferenceException) { running = true; }
            }
        }
        return running;
    }

    private static string InstalledGame()
    {
        foreach (string key in new[] { @"HKEY_CURRENT_USER\Software\Blizzard Entertainment\Warcraft III",
            @"HKEY_LOCAL_MACHINE\Software\WOW6432Node\Blizzard Entertainment\Warcraft III",
            @"HKEY_LOCAL_MACHINE\Software\Blizzard Entertainment\Warcraft III" })
        {
            var folder = Registry.GetValue(key, "InstallPath", null) as string;
            if (string.IsNullOrEmpty(folder)) continue;
            string file = Path.Combine(folder, "war3.exe");
            if (File.Exists(file)) return file;
        }
        return null;
    }

    private static bool IsAdministrator()
    {
        using (WindowsIdentity identity = WindowsIdentity.GetCurrent())
            return new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator);
    }

    private const string War3RegistryPath = @"Software\Blizzard Entertainment\Warcraft III";
    private const string OpenGLValueName = "Gfx OpenGL";

    private static bool War3OpenGLEnabled()
    {
        using (RegistryKey key = Registry.CurrentUser.OpenSubKey(War3RegistryPath))
            return key != null && object.Equals(key.GetValue(OpenGLValueName), 1);
    }

    private static void EnsureWar3OpenGL()
    {
        if (War3OpenGLEnabled()) return;
        using (RegistryKey key = Registry.CurrentUser.CreateSubKey(War3RegistryPath))
            key.SetValue(OpenGLValueName, 1, RegistryValueKind.DWord);
    }

    private static string UnpackEmbeddedDll()
    {
        string folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "NexusWC3");
        Directory.CreateDirectory(folder);
        string path = Path.Combine(folder, "Nexus.dll");
        if (File.Exists(path)) File.Delete(path);
        using (Stream input = Assembly.GetExecutingAssembly().GetManifestResourceStream("Nexus.dll"))
        {
            if (input == null) throw new InvalidOperationException("This NexusLauncher build does not contain Nexus.dll. Rebuild with compiler.bat.");
            using (FileStream output = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.Read)) input.CopyTo(output);
        }
        return path;
    }

    private static Process GameProcess()
    {
        foreach (string name in new[] { "war3", "Warcraft III", "Frozen Throne" })
            foreach (Process process in Process.GetProcessesByName(name))
            {
                try
                {
                    foreach (ProcessModule module in process.Modules)
                        if (string.Equals(module.ModuleName, "Game.dll", StringComparison.OrdinalIgnoreCase)) return process;
                }
                catch (Win32Exception) { }
                catch (InvalidOperationException) { }
                process.Dispose();
            }
        return null;
    }

    private static bool HasNexus(Process process)
    {
        try { foreach (ProcessModule module in process.Modules) if (string.Equals(module.ModuleName, "Nexus.dll", StringComparison.OrdinalIgnoreCase)) return true; }
        catch (Win32Exception) { }
        catch (InvalidOperationException) { }
        return false;
    }

    private static void Inject(Process process, string dll)
    {
        IntPtr target = OpenProcess(ProcessCreateThread | ProcessQueryInformation | ProcessVmOperation | ProcessVmWrite | ProcessVmRead, false, process.Id);
        if (target == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "Cannot open Warcraft III. Run NexusLauncher at the same privilege level as the game.");
        IntPtr remote = IntPtr.Zero, thread = IntPtr.Zero;
        try
        {
            byte[] bytes = System.Text.Encoding.Unicode.GetBytes(dll + '\0');
            remote = VirtualAllocEx(target, IntPtr.Zero, (UIntPtr)bytes.Length, MemCommit | MemReserve, PageReadWrite);
            if (remote == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "Cannot allocate memory in Warcraft III.");
            IntPtr written;
            if (!WriteProcessMemory(target, remote, bytes, bytes.Length, out written) || written.ToInt64() != bytes.Length)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Cannot write the DLL path into Warcraft III.");
            IntPtr loadLibrary = GetProcAddress(GetModuleHandle("kernel32.dll"), "LoadLibraryW");
            thread = CreateRemoteThread(target, IntPtr.Zero, 0, loadLibrary, remote, 0, IntPtr.Zero);
            if (thread == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "Cannot start the DLL loader thread.");
            uint wait = WaitForSingleObject(thread, 15000);
            if (wait == WaitTimeout) throw new TimeoutException("Warcraft III did not finish loading Nexus.dll within 15 seconds.");
            if (wait != WaitObject0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Waiting for the DLL loader thread failed.");
            uint module;
            if (!GetExitCodeThread(thread, out module))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Could not read the DLL loader thread result.");
            if (module == 0) throw new InvalidOperationException("Warcraft III could not load Nexus.dll.");
        }
        finally
        {
            if (thread != IntPtr.Zero) CloseHandle(thread);
            if (remote != IntPtr.Zero) VirtualFreeEx(target, remote, UIntPtr.Zero, MemRelease);
            CloseHandle(target);
        }
    }

    [STAThread]
    public static void Main(string[] args)
    {
        try { Run(args); }
        catch (Exception e) { ReportError(e); }
    }

    private static void Run(string[] args)
    {
        string game = args.Length == 0 ? InstalledGame() : Path.GetFullPath(args[0]);
        if (game != null && (!File.Exists(game) || !string.Equals(Path.GetFileName(game), "war3.exe", StringComparison.OrdinalIgnoreCase)))
        {
            ReportError(new FileNotFoundException("Select war3.exe from your Warcraft III installation.", game));
            return;
        }
        Window window;
        using (var resource = Assembly.GetExecutingAssembly().GetManifestResourceStream("Launcher.xaml"))
            window = (Window)XamlReader.Load(resource);
        ApplyMenuTheme(window);
        try { if (!IsRunning(game)) EnsureWar3OpenGL(); }
        catch (Exception e) { ReportError(new InvalidOperationException("Unable to enable the Warcraft III OpenGL renderer.", e), window); }
        if (!IsAdministrator())
            MessageBox.Show(window, "Administrator rights aren't enabled; the cheat will fail to load.", "Nexus", MessageBoxButton.OK, MessageBoxImage.Warning);
        var play = (Button)window.FindName("Play");
        var status = (TextBlock)window.FindName("Status");
        var auto = (CheckBox)window.FindName("Auto");
        bool injecting = false;
        bool automaticAttemptFailed = false;
        Action inject = delegate {
            if (injecting) return;
            if (auto.IsChecked == true && automaticAttemptFailed) return;
            Process target = GameProcess();
            if (target == null) { status.Text = "Waiting for Warcraft III to finish loading..."; return; }
            if (HasNexus(target)) { status.Text = "Nexus is already loaded."; target.Dispose(); return; }
            injecting = true;
            status.Text = "Injecting Nexus...";
            ThreadPool.QueueUserWorkItem(delegate {
                try {
                    Inject(target, UnpackEmbeddedDll());
                    window.Dispatcher.BeginInvoke(new Action(delegate { status.Text = "Nexus injected successfully."; }));
                } catch (Exception e) {
                    window.Dispatcher.BeginInvoke(new Action(delegate {
                        automaticAttemptFailed = true;
                        status.Text = "Injection failed.";
                        ReportError(e, window);
                    }));
                } finally { target.Dispose(); injecting = false; }
            });
        };
        Action refresh = delegate {
            bool running = IsRunning(game);
            if (!running) {
                automaticAttemptFailed = false;
                if (!injecting) status.Text = "Waiting for Warcraft III...";
            } else if (!injecting && !status.Text.StartsWith("Nexus")) {
                status.Text = "Warcraft III is running.";
            }
            play.IsEnabled = !running;
            if (auto.IsChecked == true && running) inject();
        };
        play.Click += delegate {
            if (game == null)
            {
                var picker = new OpenFileDialog { Title = "Select Warcraft III", Filter = "Warcraft III (war3.exe)|war3.exe" };
                if (picker.ShowDialog(window) != true) return;
                if (!string.Equals(Path.GetFileName(picker.FileName), "war3.exe", StringComparison.OrdinalIgnoreCase))
                {
                    ReportError(new ArgumentException("Select war3.exe from your Warcraft III installation."), window);
                    return;
                }
                game = picker.FileName;
            }
            try
            {
                if (!IsRunning(game))
                {
                    EnsureWar3OpenGL();
                    using (Process.Start(new ProcessStartInfo(game) { WorkingDirectory = Path.GetDirectoryName(game) })) { }
                }
            }
            catch (Exception e) { ReportError(e, window); }
            refresh();
        };
        ((Button)window.FindName("Inject")).Click += delegate {
            if (IsRunning(game) && !War3OpenGLEnabled())
            {
                MessageBox.Show(window,
                    "The OpenGL registry setting is missing or disabled. Close Warcraft III and relaunch it from Nexus, then try again.",
                    "Warcraft III restart required", MessageBoxButton.OK, MessageBoxImage.Warning);
                return;
            }
            inject();
        };
        ((Button)window.FindName("MinimizeButton")).Click += delegate { window.WindowState = WindowState.Minimized; };
        ((Button)window.FindName("CloseButton")).Click += delegate { window.Close(); };
        ((Grid)window.FindName("TitleBar")).MouseLeftButtonDown += delegate(object sender, MouseButtonEventArgs e) {
            if (e.ButtonState == MouseButtonState.Pressed) window.DragMove();
        };
        var timer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };
        timer.Tick += delegate { refresh(); };
        window.Closed += delegate { timer.Stop(); };
        refresh();
        timer.Start();
        var application = new Application();
        application.DispatcherUnhandledException += delegate(object sender, DispatcherUnhandledExceptionEventArgs e) {
            ReportError(e.Exception, window);
            e.Handled = true;
        };
        application.Run(window);
    }
}
