# minimized.ps1 - ярлик nx.exe запускає його згорнутим (щоб не висіла чорна консоль): вікно програми однаково має бути
# на екрані, а не на панелі задач (nxhost-nx/hostwin32.nx, ShowWindow). Справжня Windows: CI мови і збірка NyxilumNode.
#   pwsh tests/window/minimized.ps1 -Exe шлях\nx.exe -Arguments програма.nx [-Shot знімок.png]
param([string]$Exe, [string[]]$Arguments, [string]$Shot = '')
$ErrorActionPreference = 'Stop'
Remove-Item Env:NX_HEADLESS -ErrorAction SilentlyContinue
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class W {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int c, uint f);
}
'@
$p = Start-Process $Exe -ArgumentList $Arguments -WindowStyle Minimized -PassThru
try {
    $h = [IntPtr]::Zero
    for ($i = 0; $i -lt 150 -and $h -eq [IntPtr]::Zero; $i++) {
        if ($p.HasExited) { throw "програма закрилась сама: код $($p.ExitCode)" }
        Start-Sleep -Milliseconds 200
        $h = [W]::FindWindowW('NyxilumSurface', [NullString]::Value)     # $null PowerShell передав би як порожній заголовок
    }
    if ($h -eq [IntPtr]::Zero) { throw 'вікно не з''явилось за 30 с' }
    $id = [uint32]0; [void][W]::GetWindowThreadProcessId($h, [ref]$id)
    if ($id -ne $p.Id) { throw "вікно чужого процесу $id, а не $($p.Id)" }
    Start-Sleep 3
    if ($p.HasExited) { throw "програма закрилась сама: код $($p.ExitCode)" }
    if (-not [W]::IsWindowVisible($h)) { throw 'вікно невидиме' }
    if ([W]::IsIconic($h)) { throw 'вікно відкрилось згорнутим' }
    if ($Shot) {
        [void][W]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 3)     # поверх усіх - для знімка
        Start-Sleep 5
        Add-Type -AssemblyName System.Windows.Forms, System.Drawing
        $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
        $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
        [System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
        $bmp.Save($Shot)
    }
    'вікно на екрані, не згорнуте'
} finally { if (-not $p.HasExited) { Stop-Process -Id $p.Id } }
