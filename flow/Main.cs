using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

[assembly: AssemblyVersion("1.3.0.0")]
[assembly: System.Runtime.Versioning.TargetFramework(".NETCoreApp,Version=v9.0")]

namespace Flow.Launcher.Plugin.QuickSwitch;

public sealed class Main : IAsyncPlugin, IDisposable
{
    private readonly object gate = new();
    private PluginInitContext context;
    private Native native;
    private string modeFile;
    private string languageFile;
    private string language = "system";
    private bool russian = System.Globalization.CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "ru";
    private string Ui(string en, string ru) => russian ? ru : en;
    private bool automatic = true;
    private bool disposed;
    private string fault;

    public Task InitAsync(PluginInitContext init)
    {
        lock (gate)
        {
            if (disposed || context != null) return Task.CompletedTask;
            context = init;
            var meta = init.CurrentPluginMetadata;
            try
            {
                if (RuntimeInformation.ProcessArchitecture != Architecture.X64)
                    throw new PlatformNotSupportedException(Ui("This build requires Flow Launcher x64.","Для этой сборки нужен Flow Launcher x64."));
                if (!string.IsNullOrEmpty(meta.PluginSettingsDirectoryPath))
                {
                    modeFile = Path.Combine(meta.PluginSettingsDirectoryPath, "mode.txt");
                    languageFile = Path.Combine(meta.PluginSettingsDirectoryPath, "language.txt");
                    if (File.Exists(languageFile)) language = File.ReadAllText(languageFile).Trim();
                    if (File.Exists(modeFile)) automatic = File.ReadAllText(modeFile).Trim() != "manual";
                }
                var folder = meta.PluginDirectory;
                if (string.IsNullOrEmpty(folder)) folder = Path.GetDirectoryName(GetType().Assembly.Location);
                native = new Native(Path.Combine(folder, "QuickSwitch.Native.dll"));
                ApplyLanguage();
                meta.PropertyChanged += MetadataChanged;
                ApplyMode();
            }
            catch (Exception ex)
            {
                fault = ex is PlatformNotSupportedException ? ex.Message :
                    Ui("Make sure the other files from the ZIP are next to plugin.json. ","Проверьте, что все файлы ZIP находятся рядом с plugin.json. ") + ex.GetType().Name;
            }
        }
        return Task.CompletedTask;
    }

    private void MetadataChanged(object sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(PluginMetadata.Disabled))
            lock (gate) { if (!disposed) ApplyMode(); }
    }

    private void ApplyMode() =>
        native.Mode(context.CurrentPluginMetadata.Disabled ? 0 : automatic ? 2 : 1);

    private void ApplyLanguage() =>
        russian = native.Language(language == "ru" ? 2 : language == "en" ? 1 : 0) == 2;

    private bool SetLanguage(string code)
    {
        lock (gate)
        {
            if (disposed) return true;
            language = code;
            ApplyLanguage();
            ApplyMode();
            try
            {
                if (languageFile != null)
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(languageFile));
                    File.WriteAllText(languageFile, language);
                }
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
            {
                context.API?.ShowMsgError("Quick Switch", Ui("Could not save your language preference.",
                    "Не удалось сохранить выбор языка."));
            }
            context.API?.ChangeQuery(context.CurrentPluginMetadata.ActionKeyword + " ", true);
            return false;
        }
    }

    private bool SetMode(bool auto)
    {
        lock (gate)
        {
            if (disposed) return true;
            automatic = auto;
            ApplyMode();
            try
            {
                if (modeFile != null)
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(modeFile));
                    File.WriteAllText(modeFile, auto ? "auto" : "manual");
                }
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
            {
                context.API?.ShowMsgError("Quick Switch", Ui("The mode will reset on restart. Could not save your preference.","Режим изменён до перезапуска. Не удалось записать настройку."));
            }
            return true;
        }
    }

    private bool Jump()
    {
        lock (gate)
        {
            if (!disposed && native.Jump() == 0)
                context.API?.ShowMsgError("Quick Switch", Ui("Open Flow from a file or folder dialog first.","Вызовите Flow из открытого диалога выбора файла или папки."));
            return true;
        }
    }

    private static Result Row(string title, string subtitle, int score, Func<bool> run) =>
        new Result {
            Title = title, SubTitle = subtitle, Score = score,
            IcoPath = "switch.ico", Action = _ => run()
        };

    public Task<List<Result>> QueryAsync(Query query, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        var rows = new List<Result>();
        lock (gate)
        {
            if (disposed || context == null || context.CurrentPluginMetadata.Disabled)
                return Task.FromResult(rows);
            if (fault != null)
            {
                rows.Add(Row(Ui("Quick Switch could not start","Quick Switch не запущен"), fault, 110, () => true));
                return Task.FromResult(rows);
            }
            string arg = (query.Search ?? "").Trim().ToLowerInvariant();
            string keyword = query.ActionKeyword ?? "qs";
            int status = native.Status();
            if (arg == "lang" || arg == "language" || arg == "язык" || arg.StartsWith("lang "))
            {
                foreach (var (code, label) in new[] { ("en", "English"), ("ru", "Русский"),
                    ("system", Ui("Use Windows language", "Как в Windows")) })
                {
                    if (arg.StartsWith("lang ") && !code.StartsWith(arg.Substring(5))) continue;
                    var mark = language == code ? "✓  " : "";
                    rows.Add(Row(mark + label, keyword + " lang " + code, 100 - rows.Count, () => SetLanguage(code)));
                }
                return Task.FromResult(rows);
            }
            string mode = automatic ? Ui("Automatic switching and Ctrl+G","Автопереход и Ctrl+G") : Ui("Ctrl+G only","Только Ctrl+G");
            if (arg == "log" || arg == "диагностика")
            {
                var buffer = new StringBuilder(3000);
                native.History(buffer, buffer.Capacity);
                foreach (string line in buffer.ToString().Split('\n', StringSplitOptions.RemoveEmptyEntries))
                    rows.Add(Row(line.TrimEnd(), "Quick Switch  ·  " + mode, 100 - rows.Count, () => true));
                if (rows.Count == 0) rows.Add(Row(Ui("No events yet","Событий пока нет"), mode, 100, () => true));
                return Task.FromResult(rows);
            }

            if (status <= 0)
            {
                string reason = status == -1 ? Ui("Exit QuickSwitch.exe from the tray. The plugin will start automatically.","Закройте QuickSwitch.exe в трее. Плагин включится автоматически.")
                              : status == 0 ? Ui("Starting…","Идёт запуск…") : Ui("Press Enter to retry.","Нажмите Enter, чтобы повторить запуск.");
                rows.Add(Row(status == -1 ? Ui("Standalone Quick Switch is already running","Quick Switch уже запущен отдельно") : "Quick Switch", reason,
                             120, () => { lock (gate) { if (!disposed) ApplyMode(); } return true; }));
            }
            else if (arg == "" || arg == "jump" || arg == "перейти")
                rows.Add(Row(Ui("Jump to the folder in Total Commander or File Explorer","Перейти в папку из TC или Проводника"),
                             Ui("Open Flow from a file dialog  ·  ","Вызовите Flow из файлового диалога  ·  ") + mode, 100, Jump));

            if ((arg == "" && automatic) || arg == "manual" || arg == "вручную")
                rows.Add(Row(Ui("Use Ctrl+G only","Оставить только Ctrl+G"), Ui("Turn off automatic switching on return","Отключить автопереход при возврате"), 85, () => SetMode(false)));
            if ((arg == "" && !automatic) || arg == "auto" || arg == "авто")
                rows.Add(Row(Ui("Enable automatic switching","Включить автопереход"), Ui("Ctrl+G will remain available","Ctrl+G тоже будет работать"), 85, () => SetMode(true)));
            if (arg == "")
                rows.Add(Row(Ui("Language", "Язык"), "English  ·  Русский  ·  " + keyword + " lang", 75,
                    () => { context.API?.ChangeQuery(keyword + " lang", true); return false; }));
            if (arg == "" || rows.Count == 0)
                rows.Add(Row(Ui("Quick Switch diagnostics","Диагностика Quick Switch"), Ui("Last 20 events  ·  ","Последние 20 событий  ·  ") + keyword + " log", 70,
                    () => { context.API?.ChangeQuery(keyword + " log", true); return false; }));
        }
        return Task.FromResult(rows);
    }

    public void Dispose()
    {
        lock (gate)
        {
            if (disposed) return;
            disposed = true;
            if (context != null) context.CurrentPluginMetadata.PropertyChanged -= MetadataChanged;
            native?.Stop();
        }
    }

    // Resolve only the library shipped beside this plugin. Don't unload code
    // that might still be servicing a request to a slow network drive.
    private sealed class Native
    {
        internal delegate int SetModeFn(int value);
        internal delegate int GetFn();
        internal delegate void StopFn();
        [UnmanagedFunctionPointer(CallingConvention.Winapi, CharSet = CharSet.Unicode)]
        internal delegate void LogFn([Out] StringBuilder buffer, int length);
        internal readonly SetModeFn Mode, Language;
        internal readonly GetFn Status, Jump;
        internal readonly StopFn Stop;
        internal readonly LogFn History;

        internal Native(string path)
        {
            IntPtr dll = NativeLibrary.Load(Path.GetFullPath(path));
            T Get<T>(string name) where T : Delegate =>
                Marshal.GetDelegateForFunctionPointer<T>(NativeLibrary.GetExport(dll, name));
            Mode = Get<SetModeFn>("QSMode");
            Language = Get<SetModeFn>("QSLanguage");
            Status = Get<GetFn>("QSStatus");
            Jump = Get<GetFn>("QSJump");
            Stop = Get<StopFn>("QSStop");
            History = Get<LogFn>("QSHistory");
        }
    }
}
