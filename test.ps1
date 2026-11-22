$ErrorActionPreference = "Stop"
docker compose up -d --build --wait
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$gatewayPort = ((Get-Content .env | Where-Object { $_ -match '^GATEWAY_PORT=' }) -replace '^GATEWAY_PORT=', '').Trim()
foreach ($service in @("user-service", "article-service", "comment-service", "report-service", "notification-service")) {
    $health = Invoke-RestMethod "http://localhost:$gatewayPort/services/$service/health"
    if ($health.status -ne "ok") { throw "Unhealthy service: $service" }
}
docker compose exec -T gateway /app/bin/event_tests
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
