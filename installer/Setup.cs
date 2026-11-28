using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading;
using System.Windows.Forms;

[assembly: AssemblyTitle("BatteryStrip Setup")]
[assembly: AssemblyProduct("BatteryStrip")]
[assembly: AssemblyVersion("1.1.0.0")]

internal static class Setup
{
    private const string Exe = "BatteryStrip.exe";
    private static readonly string Title = Text("BatteryStrip Setup", "Установка BatteryStrip");
    private const string WindowClass = "PeripheralBatteryStrip.Window.1";

    [DllImport("kernel32.dll")]
    private static extern ushort GetUserDefaultUILanguage();

    private static string Text(string english, string russian)
    {
        // The low ten bits of a Windows LANGID identify the primary language.
        return (GetUserDefaultUILanguage() & 0x3ff) == 0x19 ? russian : english;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindow(string className, string title);
    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("user32.dll")]
    private static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);

    private static string Hash(Stream stream)
    {
        using (var sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "");
    }

    private static string HashFile(string path)
    {
        using (var stream = File.OpenRead(path)) return Hash(stream);
    }

    private static Stream Payload()
    {
        return Assembly.GetExecutingAssembly().GetManifestResourceStream(Exe);
    }

    private static string Verify()
    {
        string expected;
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("BatteryStrip.sha256"))
        using (var text = new StreamReader(stream)) expected = text.ReadToEnd().Trim();
        using (var stream = Payload())
            if (Hash(stream) != expected) throw new InvalidDataException(Text("The application in this installer failed its integrity check.", "Нарушена целостность программы в установщике."));
        return expected;
    }

    private static bool SamePath(string first, string second)
    {
        return !String.IsNullOrEmpty(first) &&
               String.Equals(Path.GetFullPath(first), Path.GetFullPath(second), StringComparison.OrdinalIgnoreCase);
    }

    private static void CheckOrdinaryPath(string path)
    {
        if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
            throw new IOException(Text("This path redirects to another folder or file. Check the path: ", "Этот путь перенаправляет в другую папку или файл. Проверьте: ") + path);
    }

    private static void StopPrevious(string destination)
    {
        IntPtr window = FindWindow(WindowClass, null);
        uint pid;
        if (window == IntPtr.Zero || GetWindowThreadProcessId(window, out pid) == 0) return;
        using (var process = Process.GetProcessById((int)pid))
        {
            if (!SamePath(process.MainModule.FileName, destination))
                throw new IOException(Text("Another copy of BatteryStrip is running. Close it from its menu and run the installer again.", "Сейчас запущена другая копия BatteryStrip. Закройте её через меню панели и запустите установщик ещё раз."));
            if (!PostMessage(window, 0x10, IntPtr.Zero, IntPtr.Zero) || !process.WaitForExit(7000))
                throw new IOException(Text("Close BatteryStrip from its menu and run the installer again.", "Закройте BatteryStrip через меню панели и повторите установку."));
        }
    }

    private static void ReplaceOrCreate(string temporary, string destination)
    {
        if (File.Exists(destination)) File.Replace(temporary, destination, null);
        else File.Move(temporary, destination);
    }

    private static void WriteApp(string folder, string hash, bool closeRunning)
    {
        string destination = Path.Combine(folder, Exe);
        string receipt = Path.Combine(folder, "installed.sha256");
        Directory.CreateDirectory(folder);
        CheckOrdinaryPath(folder);
        if (File.Exists(receipt)) CheckOrdinaryPath(receipt);
        string previous = "";
        if (File.Exists(destination))
        {
            CheckOrdinaryPath(destination);
            previous = HashFile(destination);
            bool recorded = File.Exists(receipt) && Array.IndexOf(File.ReadAllLines(receipt), previous) >= 0;
            if (previous == hash && recorded) return;
            if (previous != hash && !recorded)
                throw new IOException(Text("This folder already contains another program. Check the file: ", "В папке уже есть другая программа. Проверьте файл: ") + destination);
        }
        string staged = Path.Combine(folder, Guid.NewGuid().ToString("N") + ".tmp");
        string proof = staged + ".sha256";
        try
        {
            using (var source = Payload())
            using (var file = new FileStream(staged, FileMode.CreateNew, FileAccess.Write)) source.CopyTo(file);
            if (HashFile(staged) != hash) throw new IOException(Text("The installed file failed its integrity check.", "Не удалось проверить установленный файл."));
            if (closeRunning) StopPrevious(destination);
            // Both hashes remain valid if Windows restarts between these two replacements.
            File.WriteAllLines(proof, new string[] { hash, previous });
            ReplaceOrCreate(proof, receipt);
            if (previous != hash) ReplaceOrCreate(staged, destination);
        }
        finally
        {
            if (File.Exists(staged)) File.Delete(staged);
            if (File.Exists(proof)) File.Delete(proof);
        }
    }

    private static void Install(string folder, string hash)
    {
        string target = Path.Combine(folder, Exe);
        string startup = Environment.GetFolderPath(Environment.SpecialFolder.Startup);
        string shortcutPath = Path.Combine(startup, "BatteryStrip.lnk");
        Directory.CreateDirectory(startup);
        dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", true));
        if (File.Exists(shortcutPath))
        {
            CheckOrdinaryPath(shortcutPath);
            dynamic existing = shell.CreateShortcut(shortcutPath);
            if (!SamePath((string)existing.TargetPath, target) || !String.IsNullOrEmpty((string)existing.Arguments))
                throw new IOException(Text("A startup shortcut for another copy of BatteryStrip already exists. Check the shortcut: ", "В автозагрузке уже есть ярлык другой копии BatteryStrip. Проверьте его: ") + shortcutPath);
        }
        string stagedLink = Path.Combine(startup, "BatteryStrip-" + Guid.NewGuid().ToString("N") + ".lnk");
        try
        {
            if (!File.Exists(shortcutPath))
            {
                dynamic link = shell.CreateShortcut(stagedLink);
                link.TargetPath = target;
                link.WorkingDirectory = folder;
                link.Description = Text("Device battery levels", "Заряд устройств");
                link.Save();
            }
            WriteApp(folder, hash, true);
            if (File.Exists(stagedLink)) File.Move(stagedLink, shortcutPath);
            Process.Start(new ProcessStartInfo(target) { WorkingDirectory = folder });
        }
        finally { if (File.Exists(stagedLink)) File.Delete(stagedLink); }
    }

    [STAThread]
    private static int Main(string[] args)
    {
        bool verifyOnly = args.Length == 1 && args[0] == "--verify";
        try
        {
            string hash = Verify();
            if (verifyOnly) return 0;
            if (args.Length != 0) return 2;
            string folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", "BatteryStrip");
            string prompt = Text("Install BatteryStrip and start it when you sign in to Windows?", "Установить BatteryStrip и запускать панель при входе в Windows?") + Environment.NewLine +
                            Environment.NewLine + folder;
            if (MessageBox.Show(prompt, Title, MessageBoxButtons.OKCancel, MessageBoxIcon.Question) != DialogResult.OK) return 0;
            bool owner;
            using (var mutex = new Mutex(true, @"Local\BatteryStrip.PerUserSetup", out owner))
            {
                if (!owner) throw new IOException(Text("The installer is already running.", "Установка уже запущена."));
                Install(folder, hash);
            }
            return 0;
        }
        catch (Exception ex)
        {
            if (!verifyOnly) MessageBox.Show(ex.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
