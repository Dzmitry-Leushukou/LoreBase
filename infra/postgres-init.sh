set -eu
psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$POSTGRES_DB" -v service_password="$GATEWAY_DB_PASSWORD" <<'SQL'
CREATE ROLE gateway LOGIN PASSWORD :'service_password';
CREATE DATABASE gateway OWNER gateway;
REVOKE CONNECT ON DATABASE gateway FROM PUBLIC;
SQL
psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$POSTGRES_DB" -v service_password="$USER_SERVICE_DB_PASSWORD" <<'SQL'
CREATE ROLE user_service LOGIN PASSWORD :'service_password';
CREATE DATABASE user_service OWNER user_service;
REVOKE CONNECT ON DATABASE user_service FROM PUBLIC;
SQL
psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$POSTGRES_DB" -v service_password="$ARTICLE_SERVICE_DB_PASSWORD" <<'SQL'
CREATE ROLE article_service LOGIN PASSWORD :'service_password';
CREATE DATABASE article_service OWNER article_service;
REVOKE CONNECT ON DATABASE article_service FROM PUBLIC;
SQL
psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$POSTGRES_DB" -v service_password="$COMMENT_SERVICE_DB_PASSWORD" <<'SQL'
CREATE ROLE comment_service LOGIN PASSWORD :'service_password';
CREATE DATABASE comment_service OWNER comment_service;
REVOKE CONNECT ON DATABASE comment_service FROM PUBLIC;
SQL
psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$POSTGRES_DB" -v service_password="$REPORT_SERVICE_DB_PASSWORD" <<'SQL'
CREATE ROLE report_service LOGIN PASSWORD :'service_password';
CREATE DATABASE report_service OWNER report_service;
REVOKE CONNECT ON DATABASE report_service FROM PUBLIC;
SQL
psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$POSTGRES_DB" -v service_password="$NOTIFICATION_SERVICE_DB_PASSWORD" <<'SQL'
CREATE ROLE notification_service LOGIN PASSWORD :'service_password';
CREATE DATABASE notification_service OWNER notification_service;
REVOKE CONNECT ON DATABASE notification_service FROM PUBLIC;
SQL
