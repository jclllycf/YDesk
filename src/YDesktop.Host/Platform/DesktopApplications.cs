using System.Diagnostics;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Imaging;
using YDesktop.Core;
using FileAttributes = System.IO.FileAttributes;
using Windows.Graphics.Imaging;
using Windows.Storage.Streams;
using System.Collections.Concurrent;

namespace YDesktop.Host.Platform;

internal static class DesktopApplications
{
    private static readonly SemaphoreSlim IconSlots=new(3);
    private static readonly ConcurrentDictionary<string,byte[]> Icons=new();
    public static Task<DesktopCollectionResult> ReadAsync() => Task.Run(() => DesktopCollection.Read(new[]
    {
        (Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "user-desktop"),
        (Environment.GetFolderPath(Environment.SpecialFolder.CommonDesktopDirectory), "public-desktop")
    }));

    public static async Task LoadIconAsync(Image image, DesktopApplication entry)
    {
        try
        {
            using var cancellation = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            if(!Icons.TryGetValue(entry.Id,out byte[]? pixels))
            {
                await IconSlots.WaitAsync(cancellation.Token);
                // A native Shell extension cannot be cancelled. Keep its slot until it actually
                // returns, even if this UI request times out, so slow extensions cannot fan out.
                var extraction=Task.Run(()=>
                {
                    try{return ShellIcon.Read(entry.ShortcutPath,64);}
                    finally{IconSlots.Release();}
                });
                pixels=await extraction.WaitAsync(cancellation.Token);
                if(pixels is null)return;
                if(Icons.Count<256)Icons.TryAdd(entry.Id,pixels);
            }
            using var stream=new InMemoryRandomAccessStream();
            var encoder=await BitmapEncoder.CreateAsync(BitmapEncoder.PngEncoderId,stream);
            encoder.SetPixelData(BitmapPixelFormat.Bgra8,BitmapAlphaMode.Premultiplied,64,64,96,96,pixels);
            await encoder.FlushAsync();stream.Seek(0);
            var bitmap=new BitmapImage();await bitmap.SetSourceAsync(stream);
            // A cached icon can finish before its Image is attached during a content rebuild.
            // Assigning here also lets that element display the result when it is loaded later.
            image.Source=bitmap;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or OperationCanceledException or System.Runtime.InteropServices.COMException) { }
    }

    public static bool Launch(DesktopApplication entry)
    {
        // Retain the original shortcut so its arguments, app identity and working directory remain Shell-owned.
        if (!DesktopApplication.IsApplicationShortcut(entry.ShortcutPath) || !File.Exists(entry.ShortcutPath)) return false;
        var attributes = File.GetAttributes(entry.ShortcutPath);
        if ((attributes & (FileAttributes.Offline | FileAttributes.ReparsePoint | (FileAttributes)0x400000)) != 0) return false;
        Process.Start(new ProcessStartInfo(entry.ShortcutPath) { UseShellExecute = true });
        return true;
    }
}
