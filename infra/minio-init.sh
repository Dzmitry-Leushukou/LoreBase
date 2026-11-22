set -eu
mc alias set local http://minio:9000 "$MINIO_ROOT_USER" "$MINIO_ROOT_PASSWORD"
mc mb --ignore-existing local/gateway
mc admin user add local "$GATEWAY_STORAGE_KEY" "$GATEWAY_STORAGE_SECRET"
printf '%s' '{"Version":"2012-10-17","Statement":[{"Effect":"Allow","Action":["s3:*"],"Resource":["arn:aws:s3:::gateway","arn:aws:s3:::gateway/*"]}]}' > /tmp/gateway.json
mc admin policy create local gateway /tmp/gateway.json
mc admin policy attach local gateway --user "$GATEWAY_STORAGE_KEY"
mc anonymous set download local/gateway/public
mc mb --ignore-existing local/user-service
mc admin user add local "$USER_SERVICE_STORAGE_KEY" "$USER_SERVICE_STORAGE_SECRET"
printf '%s' '{"Version":"2012-10-17","Statement":[{"Effect":"Allow","Action":["s3:*"],"Resource":["arn:aws:s3:::user-service","arn:aws:s3:::user-service/*"]}]}' > /tmp/user-service.json
mc admin policy create local user-service /tmp/user-service.json
mc admin policy attach local user-service --user "$USER_SERVICE_STORAGE_KEY"
mc anonymous set download local/user-service/public
mc mb --ignore-existing local/article-service
mc admin user add local "$ARTICLE_SERVICE_STORAGE_KEY" "$ARTICLE_SERVICE_STORAGE_SECRET"
printf '%s' '{"Version":"2012-10-17","Statement":[{"Effect":"Allow","Action":["s3:*"],"Resource":["arn:aws:s3:::article-service","arn:aws:s3:::article-service/*"]}]}' > /tmp/article-service.json
mc admin policy create local article-service /tmp/article-service.json
mc admin policy attach local article-service --user "$ARTICLE_SERVICE_STORAGE_KEY"
mc anonymous set download local/article-service/public
mc mb --ignore-existing local/comment-service
mc admin user add local "$COMMENT_SERVICE_STORAGE_KEY" "$COMMENT_SERVICE_STORAGE_SECRET"
printf '%s' '{"Version":"2012-10-17","Statement":[{"Effect":"Allow","Action":["s3:*"],"Resource":["arn:aws:s3:::comment-service","arn:aws:s3:::comment-service/*"]}]}' > /tmp/comment-service.json
mc admin policy create local comment-service /tmp/comment-service.json
mc admin policy attach local comment-service --user "$COMMENT_SERVICE_STORAGE_KEY"
mc anonymous set download local/comment-service/public
mc mb --ignore-existing local/report-service
mc admin user add local "$REPORT_SERVICE_STORAGE_KEY" "$REPORT_SERVICE_STORAGE_SECRET"
printf '%s' '{"Version":"2012-10-17","Statement":[{"Effect":"Allow","Action":["s3:*"],"Resource":["arn:aws:s3:::report-service","arn:aws:s3:::report-service/*"]}]}' > /tmp/report-service.json
mc admin policy create local report-service /tmp/report-service.json
mc admin policy attach local report-service --user "$REPORT_SERVICE_STORAGE_KEY"
mc anonymous set download local/report-service/public
mc mb --ignore-existing local/notification-service
mc admin user add local "$NOTIFICATION_SERVICE_STORAGE_KEY" "$NOTIFICATION_SERVICE_STORAGE_SECRET"
printf '%s' '{"Version":"2012-10-17","Statement":[{"Effect":"Allow","Action":["s3:*"],"Resource":["arn:aws:s3:::notification-service","arn:aws:s3:::notification-service/*"]}]}' > /tmp/notification-service.json
mc admin policy create local notification-service /tmp/notification-service.json
mc admin policy attach local notification-service --user "$NOTIFICATION_SERVICE_STORAGE_KEY"
mc anonymous set download local/notification-service/public
