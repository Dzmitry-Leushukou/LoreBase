CREATE TABLE notification_types (id SMALLINT PRIMARY KEY,name TEXT NOT NULL UNIQUE,event_type TEXT NOT NULL UNIQUE);
INSERT INTO notification_types VALUES
(1,'edit_approved','article.edit.approved'),(2,'edit_rejected','article.edit.rejected'),
(3,'edit_outdated','article.edit.outdated'),(4,'report_resolved','report.resolved'),
(5,'ban','user.banned'),(6,'comment_reply','comment.reply.created');
CREATE TABLE notifications (
    id UUID PRIMARY KEY,
    recipient_id UUID NOT NULL,
    type_id SMALLINT NOT NULL REFERENCES notification_types(id),
    object_id TEXT NOT NULL,
    data JSONB NOT NULL,
    is_read BOOLEAN NOT NULL DEFAULT false,
    created_at TIMESTAMPTZ NOT NULL DEFAULT clock_timestamp(),
    deleted_at TIMESTAMPTZ
);
CREATE INDEX notifications_recipient ON notifications(recipient_id,created_at,id);
