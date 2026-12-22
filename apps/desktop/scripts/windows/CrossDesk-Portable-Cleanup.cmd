@echo off
rem Removes what the portable CrossDesk left on this computer outside its folder.
rem The data and logs folders next to this file are never touched.
set "CROSSDESK_CLEANUP=%~f0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "$t = [IO.File]::ReadAllText($env:CROSSDESK_CLEANUP); Invoke-Expression $t.Substring($t.LastIndexOf('#POWERSHELL#'))"
pause
exit /b
#POWERSHELL#
$ErrorActionPreference = 'Stop'
function Remove-CrossDeskTraces {
    $folder = Split-Path -Parent $env:CROSSDESK_CLEANUP
    $uninstall = 'Microsoft\Windows\CurrentVersion\Uninstall\CrossDesk'
    if ((Test-Path "HKLM:\SOFTWARE\$uninstall") -or (Test-Path "HKLM:\SOFTWARE\WOW6432Node\$uninstall")) {
        Write-Host 'CrossDesk is also installed on this computer and uses the same settings.'
        Write-Host 'Nothing was changed. Uninstall it first if you want to remove everything.'
        return
    }
    if (Get-Process -Name CrossDesk -ErrorAction SilentlyContinue) {
        Write-Host 'CrossDesk is running. Exit it from the tray icon, then run this again.'
        return
    }

    # Older portable versions saved passwords in Windows Credential Manager.
    $credentials = @(cmdkey.exe /list | ForEach-Object {
        if ($_ -match '(CrossDesk/(Connection|WindowsUnlock|LinuxUnlock)/\S+)') { $Matches[1] }
    } | Select-Object -Unique)
    $userKey = 'HKCU:\Software\CrossDesk'
    $helperLogs = Join-Path $env:LOCALAPPDATA 'CrossDesk\logs\session_helper'
    $service = Get-CimInstance Win32_Service -Filter "Name='CrossDeskService'"
    $ownService = $service -and $service.PathName -and
        $service.PathName.TrimStart('"').StartsWith($folder.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)
    $machineKey = 'HKLM:\SOFTWARE\CrossDesk'
    $machineValues = @()
    if (Test-Path $machineKey) {
        $machineValues = @((Get-Item $machineKey).Property | Where-Object { $_ -like 'LastAttachedDisplayMode*' })
    }
    $elevate = $ownService -or $machineValues.Count -or (Test-Path "$machineKey\Unattended")

    Write-Host 'Found outside the CrossDesk folder:'
    Write-Host "  Saved passwords in Credential Manager: $($credentials.Count)"
    Write-Host "  User registry key:                     $(Test-Path $userKey)"
    Write-Host "  Helper logs in AppData:                $(Test-Path $helperLogs)"
    Write-Host "  CrossDesk service from this folder:    $([bool]$ownService)"
    Write-Host "  Machine registry values:               $([bool]($machineValues.Count -or (Test-Path "$machineKey\Unattended")))"
    if ($service -and !$ownService) {
        Write-Host "  Another CrossDesk service is left alone: $($service.PathName)"
        $elevate = $false
    }
    Write-Host ''
    Write-Host 'Other portable copies on this computer lose passwords they saved in Credential Manager.'
    if ((Read-Host 'Remove these items? Type y to continue') -ne 'y') { Write-Host 'Nothing was changed.'; return }

    foreach ($target in $credentials) { cmdkey.exe "/delete:$target" | Out-Null }
    if (Test-Path $userKey) { Remove-Item $userKey -Recurse }
    if (Test-Path $helperLogs) { Remove-Item -LiteralPath $helperLogs -Recurse }

    if ($elevate) {
        # Driver records stay: the CrossDesk installer needs them to remove drivers later.
        $steps = @('$ErrorActionPreference = "Stop"')
        if ($ownService) {
            $exe = (Join-Path $folder 'crossdesk_service.exe').Replace("'", "''")
            $steps += "& '$exe' --uninstall; if (`$LASTEXITCODE) { exit 1 }"
        }
        $steps += "if (Test-Path '$machineKey\Unattended') { Remove-Item '$machineKey\Unattended' -Recurse }"
        foreach ($name in $machineValues) { $steps += "Remove-ItemProperty '$machineKey' -Name '$name'" }
        $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($steps -join "`n"))
        $process = Start-Process powershell.exe -Verb RunAs -Wait -PassThru -WindowStyle Hidden -ArgumentList '-NoProfile', '-EncodedCommand', $encoded
        if ($process.ExitCode) { throw 'The CrossDesk service or its machine settings could not be removed.' }
    }
    Write-Host 'Done.'
    Write-Host 'Drivers are not removed. If CrossDesk installed them, use Device Manager for'
    Write-Host '"USB Mobile Monitor Virtual Display" and Windows Settings > Apps for "VB-CABLE".'
}
try { Remove-CrossDeskTraces } catch { Write-Host "Cleanup stopped: $_" }
