# Runs the SpookySpores Automation suite headless (UnrealEditor-Cmd, no rendering).
# All green: prints totals and the 10 slowest groups. Any failure: prints failed tests and error lines, exit code 1.
# Usage: powershell -File scripts/run-tests.ps1 [-Filter SpookySpores.Save] [-Engine "C:\...\UE_5.8"]
# Prerequisites: Unreal editor and Rider closed, Development Editor build up to date.
param(
    [string]$Engine = "C:\Program Files\Epic Games\UE_5.8",
    [string]$Filter = "SpookySpores"
)

$Project = (Resolve-Path "$PSScriptRoot\..\Spooky_Spores.uproject").Path
$Report  = Join-Path $env:TEMP "spooky-test-report"
Remove-Item $Report -Recurse -Force -ErrorAction SilentlyContinue

$Log = Join-Path $env:TEMP "spooky-test.log"
Remove-Item $Log -Force -ErrorAction SilentlyContinue

# No -stdout: the engine log goes to a file, only the summary is printed.
$Watch = [System.Diagnostics.Stopwatch]::StartNew()
& "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $Project `
    "-ExecCmds=Automation RunTests $Filter; Quit" `
    "-ReportExportPath=$Report" "-abslog=$Log" -nullrhi -unattended -nosplash -nosound -NoP4 | Out-Null
$Watch.Stop()
Write-Host ("`nWall clock (including editor startup): {0:N1}s" -f $Watch.Elapsed.TotalSeconds)

$Index = Join-Path $Report "index.json"
if (-not (Test-Path $Index)) { Write-Error "No report produced at $Index"; exit 2 }
$Tests = (Get-Content $Index -Raw | ConvertFrom-Json).tests

# Spec = full test path minus its last segment (the It name)
function Get-SpecName($Test) {
    $Parts = $Test.fullTestPath -split '\.'
    return ($Parts[0..($Parts.Count - 2)] -join '.')
}

$Groups = $Tests | Group-Object { Get-SpecName $_ } | ForEach-Object {
    [pscustomobject]@{
        Spec    = $_.Name
        Tests   = $_.Count
        Seconds = [math]::Round(($_.Group | Measure-Object duration -Sum).Sum, 2)
        Failed  = @($_.Group | Where-Object { $_.state -ne 'Success' }).Count
    }
} | Sort-Object Seconds -Descending

$Total  = ($Tests | Measure-Object duration -Sum).Sum
$Failed = ($Groups | Measure-Object Failed -Sum).Sum

if ($Failed -gt 0) {
    Write-Host "`n===== FAILED TESTS =====" -ForegroundColor Red
    # Failed test names, then the engine errors/warnings logged by the automation framework.
    Select-String -Path $Log -Pattern 'Test Completed\. Result=\{(Fail|Not Run)' |
        ForEach-Object { ($_.Line -replace '^.*Path=\{', '' -replace '\}\s*$', '') } | Sort-Object -Unique
    Write-Host "`n----- Error lines -----" -ForegroundColor Red
    Select-String -Path $Log -Pattern 'LogAutomation.*Error:|Error: ' | ForEach-Object { $_.Line } | Select-Object -First 60
    Write-Host "`nFull log: $Log"
} else {
    $Groups | Select-Object -First 10 | Format-Table -AutoSize
}
Write-Host ("Tests: {0}  |  Sum of durations: {1:N1}s  |  Failed: {2}" -f $Tests.Count, $Total, $Failed)

$Csv = Join-Path $PSScriptRoot "..\Saved\test-durations.csv"
$Groups | Export-Csv $Csv -NoTypeInformation
Write-Host "CSV: $Csv"
exit ([int]($Failed -gt 0))
