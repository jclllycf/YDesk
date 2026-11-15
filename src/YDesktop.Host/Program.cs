using System.Security.Principal;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;

namespace YDesktop.Host;

internal static class Program
{
    [STAThread]
    private static int Main(string[] args)
    {
        if (new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator)) return 3;
        try
        {
            var root = RuntimePaths.ValidateRoot(args);
            RuntimePaths.Initialize(root,args.Contains("--glass-preview"));
            using var instance = new PreviewInstance(root);
            if (args.Contains("--quit")) { instance.SignalQuit(); return 0; }
            if (!instance.IsOwner) { instance.SignalShow(); return 0; }
            RuntimePaths.TryLog("session-start",new{pid=Environment.ProcessId,profile=RuntimePaths.ProfileName,ui="WinUI3",catalog="desktop"});
            WinRT.ComWrappersSupport.InitializeComWrappers();
            RuntimePaths.TryLog("comwrappers-ready");
            Application.Start(initialization =>
            {
                RuntimePaths.TryLog("application-start-callback");
                SynchronizationContext.SetSynchronizationContext(new DispatcherQueueSynchronizationContext(DispatcherQueue.GetForCurrentThread()));
                try { _ = new PreviewApp(instance, args.Contains("--smoke"),args.Contains("--material-probe")); }
                catch(Exception ex) { RuntimePaths.TryLog("application-init-failed",new{ex.Message,ex.StackTrace});throw; }
            });
            return 0;
        }
        catch (Exception ex)
        {
            RuntimePaths.TryLog("startup-failed", new { type = ex.GetType().Name, ex.Message, ex.StackTrace });
            return 1;
        }
    }
}
