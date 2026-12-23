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
    # The driver tool needs administrator rights even to list devices, so look
    # in the registry. Only a driver CrossDesk recorded is known to be its own.
    $driver = @(Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Enum\ROOT\*\*' -Name HardwareID -ErrorAction SilentlyContinue |
        Where-Object { $_.HardwareID -contains 'usbmmidd' }).Count -gt 0
    $marker = (Get-ItemProperty $machineKey -ErrorAction SilentlyContinue).UsbmmiddDriverInstalled
    $toolName = if ([Environment]::Is64BitOperatingSystem) { 'deviceinstaller64.exe' } else { 'deviceinstaller.exe' }
    $tool = Join-Path $folder "usbmmidd_v2\$toolName"
    $driverText = if (!$driver) { 'False' } elseif ($marker -eq 1) { 'True, installed by CrossDesk' } else { 'True, but maybe installed by another program' }

    Write-Host 'Found outside the CrossDesk folder:'
    Write-Host "  Saved passwords in Credential Manager: $($credentials.Count)"
    Write-Host "  User registry key:                     $(Test-Path $userKey)"
    Write-Host "  Helper logs in AppData:                $(Test-Path $helperLogs)"
    Write-Host "  CrossDesk service from this folder:    $([bool]$ownService)"
    Write-Host "  Machine registry key:                  $(Test-Path $machineKey)"
    Write-Host "  Virtual display driver:                $driverText"
    $otherService = $service -and !$ownService
    if ($otherService) {
        Write-Host "  Another CrossDesk copy has a service: $($service.PathName)"
        Write-Host '  Its service, the machine registry key and the driver are left alone.'
    }
    Write-Host ''
    Write-Host 'Other portable copies on this computer lose passwords they saved in Credential Manager.'
    if ((Read-Host 'Remove these items? Type y to continue') -ne 'y') { Write-Host 'Nothing was changed.'; return }
    $removeDriver = $driver -and !$otherService
    if ($removeDriver -and !(Test-Path -LiteralPath $tool)) {
        Write-Host "The driver stays: $tool is missing."
        $removeDriver = $false
    }
    if ($removeDriver -and $marker -ne 1) {
        Write-Host 'There is no record that CrossDesk installed the virtual display driver.'
        $removeDriver = (Read-Host 'Another program may need it. Remove it anyway? Type y to remove') -eq 'y'
    }
    # The key records who installed the driver, so it must not go first.
    $removeKey = (Test-Path $machineKey) -and (!$driver -or $removeDriver)

    foreach ($target in $credentials) { cmdkey.exe "/delete:$target" | Out-Null }
    if (Test-Path $userKey) { Remove-Item $userKey -Recurse }
    if (Test-Path $helperLogs) { Remove-Item -LiteralPath $helperLogs -Recurse }

    $exitCode = 0
    if (!$otherService -and ($ownService -or $removeDriver -or $removeKey -or $machineValues.Count -or (Test-Path "$machineKey\Unattended"))) {
        $quote = { param($text) "'" + $text.Replace("'", "''") + "'" }
        $steps = @("`$key = '$machineKey'", "`$removeKey = $([int]$removeKey)", '$service = $tool = $null')
        if ($ownService) { $steps += '$service = ' + (& $quote (Join-Path $folder 'crossdesk_service.exe')) }
        if ($removeDriver) { $steps += '$tool = ' + (& $quote $tool) }
        # Follows the CrossDesk uninstaller, including the driver record: 2 means
        # that a removal was tried, so a driver found later is not surely ours.
        $steps += @'
$ErrorActionPreference = 'Stop'
if ($service) { & $service --uninstall; if ($LASTEXITCODE) { exit 1 } }
if (Test-Path "$key\Unattended") { Remove-Item "$key\Unattended" -Recurse }
if (Test-Path $key) {
    foreach ($name in @((Get-Item $key).Property) -like 'LastAttachedDisplayMode*') { Remove-ItemProperty $key -Name $name }
}
if ($tool) {
    if ((Get-ItemProperty $key -ErrorAction SilentlyContinue).UsbmmiddDriverInstalled -eq 1) {
        Set-ItemProperty $key -Name UsbmmiddDriverInstalled -Value 2
    }
    Set-Location -LiteralPath (Split-Path -Parent $tool)
    foreach ($monitor in 1..4) { & $tool enableidd 0 | Out-Null; if ($LASTEXITCODE) { break } }
    & $tool stop usbmmidd | Out-Null
    & $tool remove usbmmidd | Out-Null
    if ($LASTEXITCODE -eq 1) { exit 3010 }
    if ($LASTEXITCODE) { exit 2 }
    # Success is also reported when a device stayed. Trust only this message.
    $left = (& $tool findall usbmmidd) -join ''
    if ($LASTEXITCODE -or $left.Trim() -cne 'No matching devices found.') { exit 2 }
}
if ($removeKey -and (Test-Path $key)) {
    # VB-CABLE setup must still see this until Windows restarts.
    if (Test-Path "$key\VbCablePendingRestart") { exit 3010 }
    Remove-Item $key -Recurse
}
exit 0
'@
        $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($steps -join "`n"))
        $process = Start-Process powershell.exe -Verb RunAs -Wait -PassThru -WindowStyle Hidden -ArgumentList '-NoProfile', '-EncodedCommand', $encoded
        $exitCode = $process.ExitCode
        if ($exitCode -notin 0, 2, 3010) { throw 'The CrossDesk service or its machine settings could not be removed.' }
    }
    if ($exitCode -eq 3010) {
        Write-Host 'Almost done. Restart Windows, then run this again to remove the rest.'
    } elseif ($exitCode -eq 2) {
        Write-Host 'The virtual display driver could not be removed. Remove "USB Mobile Monitor'
        Write-Host 'Virtual Display" in Device Manager, then run this again to remove the registry key.'
    } else {
        Write-Host 'Done.'
        if ($driver -and !$removeDriver) { Write-Host 'The virtual display driver and the machine registry key were kept.' }
    }
    Write-Host 'VB-CABLE is not removed. If nothing else uses it, uninstall it in Windows Settings > Apps.'
}
try { Remove-CrossDeskTraces } catch { Write-Host "Cleanup stopped: $_" }
