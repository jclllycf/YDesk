using System.Runtime.InteropServices;
using System.Text;

namespace YDesktop.Host.Platform;

internal static class ShellIcon
{
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    private struct FileInfo
    {
        public nint Icon; public int Index; public uint Attributes;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=260)] public string Display;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=80)] public string Type;
    }
    [StructLayout(LayoutKind.Sequential)] private struct BitmapHeader
    {
        public uint Size;public int Width,Height;public ushort Planes,BitCount;public uint Compression,ImageSize;
        public int XPels,YPels;public uint Used,Important;
    }
    [ComImport,Guid("46EB5926-582E-4017-9FDF-E8998DAA0950"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IImageList
    {
        void Add(nint bitmap,nint mask,out int index);
        void ReplaceIcon(int index,nint icon,out int replaced);
        void SetOverlayImage(int image,int overlay);
        void Replace(int index,nint bitmap,nint mask);
        void AddMasked(nint bitmap,uint color,out int index);
        void Draw(nint parameters);
        void Remove(int index);
        void GetIcon(int index,int flags,out nint icon);
    }
    [DllImport("shell32.dll",CharSet=CharSet.Unicode)] private static extern nint SHGetFileInfo(string path,uint attributes,out FileInfo info,uint size,uint flags);
    [DllImport("shell32.dll",PreserveSig=true)] private static extern int SHGetImageList(int size,ref Guid iid,[MarshalAs(UnmanagedType.Interface)]out IImageList list);
    [DllImport("user32.dll")] private static extern bool DestroyIcon(nint icon);
    [DllImport("user32.dll")] private static extern bool DrawIconEx(nint dc,int x,int y,nint icon,int width,int height,uint step,nint brush,uint flags);
    [DllImport("gdi32.dll")] private static extern nint CreateCompatibleDC(nint dc);
    [DllImport("gdi32.dll")] private static extern bool DeleteDC(nint dc);
    [DllImport("gdi32.dll")] private static extern nint CreateDIBSection(nint dc,ref BitmapHeader header,uint usage,out nint pixels,nint section,uint offset);
    [DllImport("gdi32.dll")] private static extern nint SelectObject(nint dc,nint obj);
    [DllImport("gdi32.dll")] private static extern bool DeleteObject(nint obj);

    public static byte[]? Read(string path,int size)
    {
        nint icon=0;IImageList? list=null;
        try
        {
            // Request the icon as well as the index, so Shell resolves shortcut icon metadata
            // before querying its shared high-resolution image list.
            if(SHGetFileInfo(path,0,out var info,(uint)Marshal.SizeOf<FileInfo>(),0x4100)==0)return null;
            icon=info.Icon;
            var iid=typeof(IImageList).GUID;
            if(SHGetImageList(2,ref iid,out list)>=0)
            {
                list.GetIcon(info.Index,1,out nint large);
                if(large!=0){if(icon!=0)DestroyIcon(icon);icon=large;}
            }
            if(icon==0 && SHGetFileInfo(path,0,out info,(uint)Marshal.SizeOf<FileInfo>(),0x100)!=0)icon=info.Icon;
            if(icon==0)return null;
            nint dc=CreateCompatibleDC(0);if(dc==0)return null;
            var header=new BitmapHeader{Size=(uint)Marshal.SizeOf<BitmapHeader>(),Width=size,Height=-size,Planes=1,BitCount=32};
            nint bitmap=0,previous=0;
            try
            {
                bitmap=CreateDIBSection(dc,ref header,0,out nint pixels,0,0);if(bitmap==0)return null;
                byte[] bytes=new byte[size*size*4];Marshal.Copy(bytes,0,pixels,bytes.Length);
                previous=SelectObject(dc,bitmap);
                if(!DrawIconEx(dc,0,0,icon,size,size,0,0,3))return null;
                Marshal.Copy(pixels,bytes,0,bytes.Length);return bytes;
            }
            finally{if(previous!=0)SelectObject(dc,previous);if(bitmap!=0)DeleteObject(bitmap);DeleteDC(dc);}
        }
        finally{if(icon!=0)DestroyIcon(icon);if(list is not null)Marshal.FinalReleaseComObject(list);}
    }
}
