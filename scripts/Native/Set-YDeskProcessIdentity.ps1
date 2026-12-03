# Adds the shared product identity and the friendly Task Manager description to
# YDesk-owned executables. Run on a build or release copy before signing.
param([Parameter(Mandatory)][string[]]$Exe, [version]$Version = '1.0.2.0', [switch]$SkipUnknown)
$ErrorActionPreference = 'Stop'
$descriptions = @{
    'ydesk.exe' = 'Ydesk'
    'ydesk-settings.exe' = 'Ydesk Settings'
    'ydesk-setup.exe' = 'Ydesk Setup'
    'ydesk-pt-host.exe' = 'Ydesk PowerToys Host'
    'ydesk-pkg.exe' = 'Ydesk Package Helper'
    'ydesk-inject.exe' = 'Ydesk Shell Integration'
    'ydesk-filesizes-worker.exe' = 'Ydesk Folder Sizes Worker'
    'pinyin-glass-preview.exe' = 'Ydesk Input Background'
    'hardware-jelly-preview.exe' = 'Ydesk Volume Background'
    'ydesk-pt-attach.exe' = 'Ydesk PowerToys Appearance Helper'
    'xamldump.exe' = 'Ydesk Panel Helper'
}
$files = @(
    foreach ($name in $Exe) {
        $file = Get-Item -LiteralPath $name
        if ($descriptions.ContainsKey($file.Name)) { $file }
        elseif (!$SkipUnknown) { throw "No YDesk identity is defined for $($file.Name)." }
    }
)
if (!$files.Count) { return }

if (!('YDeskVersionResource' -as [type])) {
    Add-Type @'
using System;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

public static class YDeskVersionResource {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr BeginUpdateResource(string file, bool erase);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool UpdateResource(IntPtr update, IntPtr type, IntPtr name, ushort language, byte[] data, uint size);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool EndUpdateResource(IntPtr update, bool discard);

    static void Align(BinaryWriter writer) {
        while ((writer.BaseStream.Position & 3) != 0) writer.Write((byte)0);
    }
    static byte[] Block(string key, byte[] data, ushort valueLength, ushort type, params byte[][] children) {
        using (var stream = new MemoryStream())
        using (var writer = new BinaryWriter(stream)) {
            writer.Write((ushort)0);
            writer.Write(valueLength);
            writer.Write(type);
            writer.Write(Encoding.Unicode.GetBytes(key + "\0"));
            Align(writer);
            writer.Write(data);
            foreach (var child in children) {
                Align(writer);
                writer.Write(child);
            }
            stream.Position = 0;
            writer.Write(checked((ushort)stream.Length));
            return stream.ToArray();
        }
    }
    static byte[] String(string key, string value) {
        return Block(key, Encoding.Unicode.GetBytes(value + "\0"), checked((ushort)(value.Length + 1)), 1);
    }
    public static void Set(string path, string description, Version version) {
        var empty = new byte[0];
        uint ms = ((uint)version.Major << 16) | (uint)version.Minor;
        uint ls = ((uint)Math.Max(0, version.Build) << 16) | (uint)Math.Max(0, version.Revision);
        byte[] fixedInfo;
        using (var stream = new MemoryStream())
        using (var writer = new BinaryWriter(stream)) {
            foreach (uint value in new uint[]{0xfeef04bd,0x10000,ms,ls,ms,ls,0x3f,0,0x40004,1,0,0,0}) writer.Write(value);
            fixedInfo = stream.ToArray();
        }
        string number = version.ToString();
        var strings = Block("StringFileInfo", empty, 0, 1, Block("040904B0", empty, 0, 1,
            String("FileDescription", description), String("FileVersion", number),
            String("ProductName", "Ydesk"), String("ProductVersion", number),
            String("OriginalFilename", Path.GetFileName(path))));
        var translation = Block("VarFileInfo", empty, 0, 1, Block("Translation", new byte[]{0x09,0x04,0xb0,0x04}, 4, 0));
        var data = Block("VS_VERSION_INFO", fixedInfo, (ushort)fixedInfo.Length, 0, strings, translation);
        var update = BeginUpdateResource(path, false);
        if (update == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        if (!UpdateResource(update, new IntPtr(16), new IntPtr(1), 1033, data, (uint)data.Length)) {
            int error = Marshal.GetLastWin32Error();
            EndUpdateResource(update, true);
            throw new Win32Exception(error);
        }
        if (!EndUpdateResource(update, false)) throw new Win32Exception(Marshal.GetLastWin32Error());
    }
}
'@
}
foreach ($file in $files) {
    $existing = $file.VersionInfo
    if ($existing.ProductName -and $existing.ProductName -cne 'Ydesk') {
        throw "Refusing to replace existing product identity on $($file.FullName)."
    }
    $description = $descriptions[$file.Name]
    if ($existing.FileDescription -ceq $description -and $existing.ProductName -ceq 'Ydesk' -and
        [version]$existing.FileVersion -eq $Version) { continue }
    if ((Get-AuthenticodeSignature -LiteralPath $file.FullName).SignerCertificate) {
        throw "Set YDesk identity before signing $($file.FullName)."
    }
    [YDeskVersionResource]::Set($file.FullName, $description, $Version)
    $readback = [Diagnostics.FileVersionInfo]::GetVersionInfo($file.FullName)
    if ($readback.FileDescription -cne $description -or $readback.ProductName -cne 'Ydesk') {
        throw "YDesk identity readback failed for $($file.FullName)."
    }
}
