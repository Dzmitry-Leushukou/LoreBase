$ErrorActionPreference = "Stop"
docker compose up -d --build --wait
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$frontendPort = ((Get-Content .env | Where-Object { $_ -match '^FRONTEND_PORT=' }) -replace '^FRONTEND_PORT=', '').Trim()
$frontend = Invoke-WebRequest "http://127.0.0.1:$frontendPort" -UseBasicParsing
if ($frontend.StatusCode -ne 200) { throw "Frontend unavailable" }
$gatewayPort = ((Get-Content .env | Where-Object { $_ -match '^GATEWAY_PORT=' }) -replace '^GATEWAY_PORT=', '').Trim()
foreach ($service in @("user-service", "article-service", "comment-service", "report-service", "notification-service")) {
    $health = Invoke-RestMethod "http://127.0.0.1:$gatewayPort/services/$service/health"
    if ($health.status -ne "ok") { throw "Unhealthy service: $service" }
}
docker compose exec -T gateway /app/bin/event_tests
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
docker compose exec -T user-service /app/bin/user_tests
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
docker compose exec -T article-service /app/bin/article_tests
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
python -m unittest discover -s tests -p "test_*_api.py" -v
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
