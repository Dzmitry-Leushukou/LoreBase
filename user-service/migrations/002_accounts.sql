CREATE TABLE roles (
    id SMALLINT PRIMARY KEY,
    name TEXT NOT NULL UNIQUE
);
INSERT INTO roles(id,name) VALUES (1,'user'),(2,'moderator'),(3,'admin'),(4,'superadmin');
CREATE TABLE permissions (
    id SMALLINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    name TEXT NOT NULL UNIQUE
);
INSERT INTO permissions(name) VALUES
('content.propose'),('comments.write'),('reports.create'),('profile.manage'),('audit.read'),
('content.moderate'),('reports.moderate'),('comments.moderate'),('users.ban'),('roles.manage'),('content.self_review');
CREATE TABLE role_permissions (
    role_id SMALLINT NOT NULL REFERENCES roles(id),
    permission_id SMALLINT NOT NULL REFERENCES permissions(id),
    PRIMARY KEY(role_id,permission_id)
);
INSERT INTO role_permissions SELECT r.id,p.id FROM roles r CROSS JOIN permissions p
WHERE p.name IN ('content.propose','comments.write','reports.create','profile.manage','audit.read')
OR (r.id>=2 AND p.name IN ('content.moderate','reports.moderate','comments.moderate','users.ban'))
OR (r.id>=3 AND p.name IN ('roles.manage','content.self_review'));
CREATE TABLE users (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    login VARCHAR(40) NOT NULL UNIQUE,
    password_hash TEXT NOT NULL,
    role_id SMALLINT NOT NULL REFERENCES roles(id),
    banned BOOLEAN NOT NULL DEFAULT FALSE,
    avatar_url TEXT,
    created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    CHECK (login ~ '^[A-Za-z0-9_]{3,40}$')
);
CREATE UNIQUE INDEX users_login_casefold ON users(lower(login));
CREATE TABLE audit_log (
    event_id UUID PRIMARY KEY,
    actor_id TEXT NOT NULL,
    actor_role_id SMALLINT NOT NULL REFERENCES roles(id),
    action TEXT NOT NULL,
    target TEXT NOT NULL,
    occurred_at TIMESTAMPTZ NOT NULL,
    data JSONB NOT NULL
);
CREATE INDEX audit_log_actor_time ON audit_log(actor_id,occurred_at DESC);
CREATE INDEX audit_log_retention ON audit_log(occurred_at);
