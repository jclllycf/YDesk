using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;

namespace YDesktop.Host;

internal sealed class PreviewInstance : IDisposable
{
    private readonly Mutex _mutex;
    private readonly EventWaitHandle _show;
    private readonly EventWaitHandle _quit;
    private RegisteredWaitHandle? _showWait, _quitWait;
    public bool IsOwner { get; }
    public PreviewInstance(string root)
    {
        string user = WindowsIdentity.GetCurrent().User?.Value ?? throw new InvalidOperationException("No user identity.");
        string key = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(root.ToUpperInvariant() + user)))[..24];
        string name = @"Local\YDesktop.R1." + key;
        _mutex = new Mutex(true, name, out bool created);
        IsOwner = created;
        _show = new EventWaitHandle(false, EventResetMode.AutoReset, name + ".show");
        _quit = new EventWaitHandle(false, EventResetMode.AutoReset, name + ".quit");
    }
    public void Listen(Action show, Action quit)
    {
        _showWait = ThreadPool.RegisterWaitForSingleObject(_show, (_, _) => show(), null, Timeout.Infinite, false);
        _quitWait = ThreadPool.RegisterWaitForSingleObject(_quit, (_, _) => quit(), null, Timeout.Infinite, false);
    }
    public void SignalShow() => _show.Set();
    public void SignalQuit() => _quit.Set();
    public void Dispose()
    {
        _showWait?.Unregister(null); _quitWait?.Unregister(null);
        _show.Dispose(); _quit.Dispose();
        if (IsOwner) _mutex.ReleaseMutex();
        _mutex.Dispose();
    }
}
