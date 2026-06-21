# run_tests.ps1 — Windows test runner for the Makefile `test` target.
#
# Invoked as:  powershell -NoProfile -ExecutionPolicy Bypass -File scripts/run_tests.ps1 <exe> [<exe> ...]
#
# Lives in a script (not inline in the Makefile recipe) so the PowerShell
# variables below are never seen by a POSIX `sh` recipe shell — GNU Make under
# MSYS2 detects OS=Windows_NT but runs recipes through sh, which would otherwise
# expand $LASTEXITCODE / $t to empty before PowerShell ran. Works the same when
# the recipe shell is cmd.exe (native Windows).
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Tests)

Write-Host '=== Running Arivular test suite ==='

$ec = 0
foreach ($t in $Tests) {
    if (-not $t) { continue }
    if (-not (Test-Path $t)) {
        Write-Host ('  SKIP ' + $t + ' (not found)')
        continue
    }
    Write-Host ('--- ' + $t + ' ---')
    & (Resolve-Path $t).Path
    if ($LASTEXITCODE -eq 0) {
        Write-Host ('  PASS ' + $t)
    } else {
        Write-Host ('  FAIL ' + $t + ' (exit ' + $LASTEXITCODE + ')')
        $ec = 1
    }
}

if ($ec -eq 0) { Write-Host '=== All tests passed ===' }
else           { Write-Host '=== FAILURES detected — see above ===' }
exit $ec
