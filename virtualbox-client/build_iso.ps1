
param(
    [string]$Vm = "UBUNTU",# the VirtualBox machine
    [string]$Wsl = "Ubuntu",# the WSL distro that compiles client-prebuilt
    [switch]$NoAttach# only make the .iso, do not touch the machine
)
$ErrorActionPreference = "Stop"
$here = $PSScriptRoot
$iso = Join-Path $here "KingdomsInRuins-Ubuntu.iso"
$stage = Join-Path $env:TEMP "kingdoms-iso"

if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory $stage | Out-Null
Copy-Item (Join-Path $here "..\client\client.c") $stage
Copy-Item (Join-Path $here "install.sh") $stage
Copy-Item (Join-Path $here "CITESTE-MA.txt") $stage

Write-Host "Compiling client-prebuilt in WSL ($Wsl)..."
$src = (wsl -d $Wsl -- wslpath -a ((Join-Path $here "..\client\client.c") -replace '\\', '/')).Trim()
$out = (wsl -d $Wsl -- wslpath -a ((Join-Path $stage "client-prebuilt") -replace '\\', '/')).Trim()
wsl -d $Wsl -- bash -c "gcc -O2 '$src' -o '$out' `$(pkg-config --cflags --libs gtk+-3.0) -lm"
if (-not (Test-Path (Join-Path $stage "client-prebuilt"))) { throw "Compiling in WSL failed." }

Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
public static class IsoWriter {
    public static void Save(object image, string path, int blockSize, int blocks) {
        IStream s = (IStream)image;
        byte[] buf = new byte[blockSize];
        IntPtr read = Marshal.AllocHGlobal(sizeof(int));
        try {
            using (FileStream f = File.Create(path)) {
                for (int i = 0; i < blocks; i++) {
                    s.Read(buf, blockSize, read);
                    f.Write(buf, 0, Marshal.ReadInt32(read));
                }
            }
        } finally { Marshal.FreeHGlobal(read); }
    }
}
'@
$fs = New-Object -ComObject IMAPI2FS.MsftFileSystemImage
$fs.FileSystemsToCreate = 3
$fs.VolumeName = "KINGDOMS"            
$fs.Root.AddTree($stage, $false)
$result = $fs.CreateResultImage()
[IsoWriter]::Save($result.ImageStream, $iso, $result.BlockSize, $result.TotalBlocks)
Remove-Item $stage -Recurse -Force
Write-Host "Made $iso"

if (-not $NoAttach) {
    $vbm = "C:\Program Files\Oracle\VirtualBox\VBoxManage.exe"
    $info = & $vbm showvminfo $Vm --machinereadable
    $drive = $info | Where-Object { $_ -match '^"(.+)-(\d+)-(\d+)"="(emptydrive|.*\.iso)"$' } | Select-Object -First 1
    if (-not $drive) { throw "The machine $Vm has no free CD drive. Add one in Settings -> Storage." }
    $null = $drive -match '^"(.+)-(\d+)-(\d+)"='
    & $vbm storageattach $Vm --storagectl $Matches[1] --port $Matches[2] --device $Matches[3] --type dvddrive --medium $iso
    Write-Host "The CD is in the drive of $Vm ($($Matches[1]) $($Matches[2]):$($Matches[3]))."
}
