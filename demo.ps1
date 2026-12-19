param(
    [switch]$SkipStart
)

$ErrorActionPreference = "Stop"
Push-Location $PSScriptRoot
try {
    if (-not (Test-Path -LiteralPath ".env")) {
        throw "Create .env from .env.example and configure it first. See README.md."
    }
    $python = Get-Command python -ErrorAction SilentlyContinue
    if (-not $python) { $python = Get-Command py -ErrorAction SilentlyContinue }
    if (-not $python) { throw "Install Python 3. See README.md." }

    if (-not $SkipStart) {
        Write-Host "Starting LoreBase (the first build can take several minutes)..."
        docker compose up -d --build --wait --wait-timeout 300
        if ($LASTEXITCODE -ne 0) { throw "Docker Compose failed with exit code $LASTEXITCODE." }
    }

    Write-Host "Preparing demo data..."
    $result = & $python.Source scripts/seed.py --heroes5 --showcase --folklore
    if ($LASTEXITCODE -ne 0) { throw "Demo seed failed with exit code $LASTEXITCODE." }
    $summary = $result | ConvertFrom-Json
    $port = "3000"
    foreach ($line in Get-Content -LiteralPath ".env") {
        if ($line -match '^\s*FRONTEND_PORT\s*=\s*(.+?)\s*$') {
            $port = $Matches[1].Trim().Trim('"').Trim("'")
        }
    }
    if ($env:FRONTEND_PORT) { $port = $env:FRONTEND_PORT }
    Write-Host ""
    Write-Host "Demo ready: http://localhost:$port"
    Write-Host "Created translations: $($summary.created_translations)"
    Write-Host "Heroes V: http://localhost:$port/wiki/heroes-v/ru"
    Write-Host "Wood Elves: http://localhost:$port/wiki/light-elves/ru"
    Write-Host "Ashen Archipelago: http://localhost:$port/wiki/ashen-archipelago/ru"
    Write-Host "Accounts: anna_lebedeva (user) / mark_holloway (moderator) / elena_voss (admin) / nina_brandt / pavel_orlov / liam_reyes / sofia_marin / james_whitlock / darya_volkova / irina_belova / tom_ashford"
    Write-Host "Password: DEMO_PASSWORD from .env"
    Write-Host "Pending proposal: $($summary.pending_proposal)"
    Write-Host "Demo report: $($summary.demo_report)"
}
finally {
    Pop-Location
}
