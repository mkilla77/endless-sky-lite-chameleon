# Puts the shortcut "Chameleon awake" for awake.pyw into the user's Startup folder and starts the program now.
# To remove it: delete that shortcut (Win+R, shell:startup) and run: python awake.pyw stop
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$program = Join-Path $here 'awake.pyw'
$pythonw = Join-Path (Split-Path -Parent (Get-Command python).Source) 'pythonw.exe'
if (-not (Test-Path $pythonw)) { Write-Output "pythonw.exe not found: $pythonw. Nothing was changed."; exit 1 }
$link = Join-Path ([Environment]::GetFolderPath('Startup')) 'Chameleon awake.lnk'
$s = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
$s.TargetPath = $pythonw
$s.Arguments = '"' + $program + '"'
$s.WorkingDirectory = $here
$s.Description = 'Keeps the USB connection of the Turbo Chameleon 64 awake (sends nothing)'
$s.Save()
# Started by Windows itself, so that it does not end with the window or app that ran this script
explorer.exe $link
Start-Sleep 4
$c = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
Write-Output "SHORTCUT: $link exists: $(Test-Path $link)"
Write-Output "STARTS: $($c.TargetPath) $($c.Arguments)"
Get-CimInstance Win32_Process -Filter "Name='pythonw.exe'" | Where-Object CommandLine -match 'awake\.pyw' | ForEach-Object {
    $parent = (Get-Process -Id $_.ParentProcessId -ErrorAction SilentlyContinue).ProcessName
    Write-Output "RUNNING: process $($_.ProcessId), started by $parent"
}
