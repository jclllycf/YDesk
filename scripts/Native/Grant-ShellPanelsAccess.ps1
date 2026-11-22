# Share the installed visual adapter with the specific Windows notification host.
# No permissions are granted to other packages or to the user's profile data.
param([Parameter(Mandatory)][string]$InstallDirectory)
$ErrorActionPreference='Stop'
$expected=[IO.Path]::GetFullPath((Join-Path $env:LOCALAPPDATA 'Programs/YDesk'))
$root=[IO.Path]::GetFullPath($InstallDirectory)
if ($root -ne $expected) { throw 'Expected the current user YDesk installation' }
$package='Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy'
if (!(Get-AppxPackage -Name 'Microsoft.Windows.ShellExperienceHost' | Where-Object PackageFamilyName -eq $package)) { return }

if (!('YDeskNotificationPackage' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Security.Principal;
public static class YDeskNotificationPackage {
    [DllImport("userenv.dll", CharSet=CharSet.Unicode)]
    private static extern int DeriveAppContainerSidFromAppContainerName(string name, out IntPtr sid);
    [DllImport("advapi32.dll")] private static extern IntPtr FreeSid(IntPtr sid);
    public static SecurityIdentifier GetSid(string name) {
        IntPtr ptr;
        Marshal.ThrowExceptionForHR(DeriveAppContainerSidFromAppContainerName(name, out ptr));
        try { return new SecurityIdentifier(ptr); } finally { FreeSid(ptr); }
    }
}
'@
}
$sid=[YDeskNotificationPackage]::GetSid($package)
$dir=Join-Path $root 'ShellPanels'
$dll=Join-Path $dir 'ydesk-shell-panels-tap.dll'
$entries=@(@{path=$root;rights='Traverse'},@{path=$dir;rights='Traverse'},@{path=$dll;rights='ReadAndExecute'})
$notification=Join-Path $dir 'Notification'
if (Test-Path -LiteralPath $notification -PathType Container) {
    $entries+=@(@{path=$notification;rights='Traverse'},@{path=(Join-Path $notification 'ydesk-notification-panels-tap.dll');rights='ReadAndExecute'})
}
foreach($entry in $entries) {
    $item=Get-Item -LiteralPath $entry.path
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected reparse point in installed ShellPanels path' }
    $rights=[Security.AccessControl.FileSystemRights]$entry.rights
    $acl=Get-Acl -LiteralPath $item.FullName
    $rule=[Security.AccessControl.FileSystemAccessRule]::new($sid,$rights,'Allow')
    $already=@($acl.GetAccessRules($true,$true,[Security.Principal.SecurityIdentifier]) | Where-Object {
        $_.IdentityReference -eq $sid -and $_.AccessControlType -eq 'Allow' -and ($_.FileSystemRights -band $rights) -eq $rights
    })
    if (!$already.Count) { $acl.AddAccessRule($rule); Set-Acl -LiteralPath $item.FullName -AclObject $acl }
}

# The input panels' host (TextInputHost, the Windows client package) loads the glass adapter in ShellPanels\InputGlass: the same read access,
# for that package only.
$inputPackage='MicrosoftWindows.Client.CBS_cw5n1h2txyewy'
$inputDir=Join-Path $dir 'InputGlass'
if ((Test-Path -LiteralPath $inputDir -PathType Container) -and (Get-AppxPackage -Name 'MicrosoftWindows.Client.CBS' | Where-Object PackageFamilyName -eq $inputPackage)) {
    $inputSid=[YDeskNotificationPackage]::GetSid($inputPackage)
    $inputEntries=@(@{path=$root;rights='Traverse'},@{path=$dir;rights='Traverse'},@{path=$inputDir;rights='Traverse'},@{path=(Join-Path $inputDir 'pinyin-glass-tap.dll');rights='ReadAndExecute'})
    foreach($entry in $inputEntries) {
        $item=Get-Item -LiteralPath $entry.path
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected reparse point in installed ShellPanels path' }
        $rights=[Security.AccessControl.FileSystemRights]$entry.rights
        $acl=Get-Acl -LiteralPath $item.FullName
        $already=@($acl.GetAccessRules($true,$true,[Security.Principal.SecurityIdentifier]) | Where-Object {
            $_.IdentityReference -eq $inputSid -and $_.AccessControlType -eq 'Allow' -and ($_.FileSystemRights -band $rights) -eq $rights
        })
        if (!$already.Count) { $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new($inputSid,$rights,'Allow')); Set-Acl -LiteralPath $item.FullName -AclObject $acl }
    }
}
