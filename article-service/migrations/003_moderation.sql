CREATE TABLE proposal_types (id SMALLINT PRIMARY KEY,name TEXT NOT NULL UNIQUE);
INSERT INTO proposal_types VALUES(1,'new_root'),(2,'new_article'),(3,'new_translation'),(4,'text_change'),(5,'move');
CREATE TABLE edit_statuses (id SMALLINT PRIMARY KEY,name TEXT NOT NULL UNIQUE);
INSERT INTO edit_statuses VALUES(1,'pending'),(2,'approved'),(3,'rejected'),(4,'outdated');
CREATE TABLE edit_proposals (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    type_id SMALLINT NOT NULL REFERENCES proposal_types(id),
    node_id UUID REFERENCES nodes(id),
    translation_id UUID REFERENCES translations(id),
    base_version_id UUID REFERENCES versions(id),
    language_id SMALLINT REFERENCES languages(id),
    title VARCHAR(250),
    new_text TEXT,
    slug VARCHAR(120) CHECK (slug ~ '^[a-z0-9]+(-[a-z0-9]+)*$'),
    target_parent_id UUID REFERENCES nodes(id),
    background_changed BOOLEAN NOT NULL DEFAULT FALSE,
    background_image_id UUID,
    author_id UUID NOT NULL,
    status_id SMALLINT NOT NULL DEFAULT 1 REFERENCES edit_statuses(id),
    moderator_id UUID,
    lease_until TIMESTAMPTZ,
    resolution_reason TEXT,
    created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    resolved_at TIMESTAMPTZ,
    CHECK ((type_id IN (1,2) AND slug IS NOT NULL AND title IS NOT NULL AND new_text IS NOT NULL AND language_id IS NOT NULL AND node_id IS NULL AND translation_id IS NULL AND base_version_id IS NULL) OR
           (type_id=3 AND node_id IS NOT NULL AND language_id IS NOT NULL AND title IS NOT NULL AND new_text IS NOT NULL AND slug IS NULL AND translation_id IS NULL AND base_version_id IS NULL) OR
           (type_id=4 AND node_id IS NULL AND translation_id IS NOT NULL AND base_version_id IS NOT NULL AND slug IS NULL AND language_id IS NULL) OR
           (type_id=5 AND node_id IS NOT NULL AND slug IS NULL AND translation_id IS NULL AND base_version_id IS NULL AND language_id IS NULL AND NOT background_changed)),
    CHECK (type_id<>1 OR target_parent_id IS NULL),
    CHECK (type_id<>2 OR target_parent_id IS NOT NULL),
    CHECK (type_id IN (1,2,5) OR target_parent_id IS NULL)
);
CREATE UNIQUE INDEX proposal_slug_reservation ON edit_proposals(slug) WHERE status_id=1 AND slug IS NOT NULL;
CREATE UNIQUE INDEX proposal_translation_reservation ON edit_proposals(node_id,language_id) WHERE status_id=1 AND type_id=3;
CREATE INDEX proposal_queue ON edit_proposals(created_at,id) WHERE status_id=1;
CREATE INDEX proposals_by_author ON edit_proposals(author_id,created_at DESC,id DESC);
CREATE INDEX proposals_by_translation ON edit_proposals(translation_id) WHERE status_id=1;
CREATE TABLE image_statuses(id SMALLINT PRIMARY KEY,name TEXT NOT NULL UNIQUE);
INSERT INTO image_statuses VALUES(1,'pending_review'),(2,'published');
CREATE TABLE image_formats(id SMALLINT PRIMARY KEY,name TEXT NOT NULL UNIQUE);
INSERT INTO image_formats VALUES(1,'png'),(2,'jpeg'),(3,'webp');
CREATE TABLE images (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    file_key TEXT NOT NULL UNIQUE,
    size BIGINT NOT NULL CHECK(size>0),
    format_id SMALLINT NOT NULL REFERENCES image_formats(id),
    status_id SMALLINT NOT NULL DEFAULT 1 REFERENCES image_statuses(id),
    edit_id UUID REFERENCES edit_proposals(id),
    translation_id UUID REFERENCES translations(id),
    created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    upload_expires_at TIMESTAMPTZ NOT NULL DEFAULT now()+interval '15 minutes',
    pending_cleaned_at TIMESTAMPTZ,
    pending_checked_at TIMESTAMPTZ,
    CHECK(edit_id IS NOT NULL OR translation_id IS NOT NULL)
);
CREATE INDEX images_by_edit ON images(edit_id);
ALTER TABLE edit_proposals ADD CONSTRAINT proposal_background_image FOREIGN KEY(background_image_id) REFERENCES images(id);
