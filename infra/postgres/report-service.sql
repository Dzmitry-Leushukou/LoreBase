CREATE TABLE report_types (id SMALLINT PRIMARY KEY,name TEXT NOT NULL UNIQUE);
INSERT INTO report_types VALUES(1,'comment'),(2,'article'),(3,'node_deletion');
CREATE TABLE report_statuses (id SMALLINT PRIMARY KEY,name TEXT NOT NULL UNIQUE);
INSERT INTO report_statuses VALUES(1,'new'),(2,'in_progress'),(3,'accepted'),(4,'rejected');
CREATE TABLE reports (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    type_id SMALLINT NOT NULL REFERENCES report_types(id),
    status_id SMALLINT NOT NULL DEFAULT 1 REFERENCES report_statuses(id),
    target_id UUID NOT NULL,
    reporter_id UUID NOT NULL,
    reason TEXT NOT NULL DEFAULT '',
    moderator_id UUID,
    lease_until TIMESTAMPTZ,
    created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    resolved_at TIMESTAMPTZ,
    resolution_reason TEXT,
    CHECK(type_id<>3 OR length(trim(reason))>0)
);
CREATE INDEX report_queue ON reports(created_at,id) WHERE status_id IN (1,2);
CREATE INDEX reports_by_reporter ON reports(reporter_id,created_at DESC,id DESC);
