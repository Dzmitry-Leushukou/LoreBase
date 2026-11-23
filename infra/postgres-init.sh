set -eu
create_service() {
    service="$1"
    password="$2"
    psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$POSTGRES_DB" -v service_name="$service" -v service_password="$password" <<'SQL'
CREATE ROLE :"service_name" LOGIN PASSWORD :'service_password';
CREATE DATABASE :"service_name" OWNER :"service_name";
REVOKE CONNECT ON DATABASE :"service_name" FROM PUBLIC;
SQL
    psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$service" -v service_name="$service" <<'SQL'
SET ROLE :"service_name";
\i /opt/lorebase/schema/common.sql
SQL
    if [ -f "/opt/lorebase/schema/$3.sql" ]; then
        psql -v ON_ERROR_STOP=1 --username "$POSTGRES_USER" --dbname "$service" -v service_name="$service" -v schema_file="/opt/lorebase/schema/$3.sql" <<'SQL'
SET ROLE :"service_name";
\i :schema_file
SQL
    fi
}
create_service gateway "$GATEWAY_DB_PASSWORD" gateway
create_service user_service "$USER_SERVICE_DB_PASSWORD" user-service
create_service article_service "$ARTICLE_SERVICE_DB_PASSWORD" article-service
create_service comment_service "$COMMENT_SERVICE_DB_PASSWORD" comment-service
create_service report_service "$REPORT_SERVICE_DB_PASSWORD" report-service
create_service notification_service "$NOTIFICATION_SERVICE_DB_PASSWORD" notification-service
