# Static PE inspection only: never loads or executes the inspected module.
Set-StrictMode -Version Latest
function Read-PeMetadata([string]$Path) {
    $b=[IO.File]::ReadAllBytes($Path)
    function U16([long]$at) { if($at -lt 0 -or $at+2 -gt $b.Length){throw 'PE offset outside file'}; [BitConverter]::ToUInt16($b,[int]$at) }
    function U32([long]$at) { if($at -lt 0 -or $at+4 -gt $b.Length){throw 'PE offset outside file'}; [BitConverter]::ToUInt32($b,[int]$at) }
    if($b.Length -lt 64 -or (U16 0) -ne 0x5A4D){throw 'Not a PE file'}
    $pe=U32 60
    if((U32 $pe) -ne 0x4550){throw 'Invalid PE signature'}
    $sections=U16 ($pe+6); $optional=$pe+24; $magic=U16 $optional
    if($magic -notin 0x10b,0x20b){throw 'Unsupported PE optional header'}
    $dd=$optional+$(if($magic -eq 0x20b){112}else{96})
    $dirCount=U32 ($dd-4); $sectionAt=$optional+(U16 ($pe+20))
    $ranges=@(for($i=0;$i -lt $sections;$i++){
        $s=$sectionAt+40*$i
        [pscustomobject]@{va=(U32 ($s+12));size=[Math]::Max((U32 ($s+8)),(U32 ($s+16)));raw=(U32 ($s+20));rawSize=(U32 ($s+16))}
    })
    function Rva([long]$v) {
        if($v -lt (U32 ($optional+60))){return $v}
        foreach($s in $ranges){if($v -ge $s.va -and $v -lt $s.va+$s.size){
            $delta=$v-$s.va; if($delta -ge $s.rawSize){throw 'RVA has no file data'}; return $s.raw+$delta
        }}
        throw 'Unmapped PE RVA'
    }
    function AsciiZ([long]$at) {
        $end=$at; while($end -lt $b.Length -and $b[$end] -ne 0 -and $end-$at -lt 32768){$end++}
        if($end -ge $b.Length -or $end-$at -eq 32768){throw 'Unterminated PE string'}
        [Text.Encoding]::ASCII.GetString($b,[int]$at,[int]($end-$at))
    }
    $imports=[Collections.Generic.List[string]]::new(); $delay=[Collections.Generic.List[string]]::new(); $exports=[Collections.Generic.List[string]]::new()
    if($dirCount -gt 1 -and (U32 ($dd+8)) -ne 0){
        $at=Rva (U32 ($dd+8))
        for($i=0;$i -lt 4096;$i++){
            $name=U32 ($at+12); if($name -eq 0){break}; $imports.Add((AsciiZ (Rva $name))); $at+=20
        }
    }
    if($dirCount -gt 13 -and (U32 ($dd+104)) -ne 0){
        $at=Rva (U32 ($dd+104))
        for($i=0;$i -lt 4096;$i++){
            $attrs=U32 $at; $name=U32 ($at+4); if($name -eq 0){break}
            if(($attrs -band 1) -eq 0){throw 'Legacy VA delay imports need explicit review'}
            $delay.Add((AsciiZ (Rva $name))); $at+=32
        }
    }
    if($dirCount -gt 0 -and (U32 $dd) -ne 0){
        $at=Rva (U32 $dd); $count=U32 ($at+24)
        if($count -gt 100000){throw 'Excessive PE export count'}
        if($count -gt 0){$names=Rva (U32 ($at+32)); for($i=0;$i -lt $count;$i++){$exports.Add((AsciiZ (Rva (U32 ($names+4*$i)))))}}
    }
    [pscustomobject]@{machine=('{0:X4}' -f (U16 ($pe+4)));format=$(if($magic -eq 0x20b){'PE32+'}else{'PE32'});
        imports=@($imports|Sort-Object -Unique);delayImports=@($delay|Sort-Object -Unique);exports=@($exports);hasClr=($dirCount -gt 14 -and (U32 ($dd+112)) -ne 0)}
}
function Get-WorkspaceModuleOutput([string]$Requested) {
    $root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
    $full=[IO.Path]::GetFullPath($(if([IO.Path]::IsPathRooted($Requested)){$Requested}else{Join-Path $root $Requested}))
    if(-not $full.StartsWith((Join-Path $root '.local\'),[StringComparison]::OrdinalIgnoreCase)){throw 'Output must remain in project .local'}
    # Refuse to traverse a junction/symlink into a second target.
    $current=$full
    while($current -and $current.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)){
        if(Test-Path -LiteralPath $current){if((Get-Item -LiteralPath $current -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Output path contains a reparse point'}}
        if($current -eq $root){break}; $current=[IO.Path]::GetDirectoryName($current)
    }
    return $full
}
