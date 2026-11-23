CREATE EXTENSION IF NOT EXISTS ltree;
CREATE TABLE languages (
    id SMALLINT PRIMARY KEY,
    code VARCHAR(2) NOT NULL UNIQUE,
    name TEXT NOT NULL UNIQUE,
    search_config REGCONFIG NOT NULL
);
INSERT INTO languages(id,code,name,search_config) VALUES (1,'en','English','english'),(2,'ru','Русский','russian');
CREATE TABLE nodes (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    slug VARCHAR(120) NOT NULL UNIQUE CHECK (slug ~ '^[a-z0-9]+(-[a-z0-9]+)*$'),
    path LTREE NOT NULL UNIQUE,
    background_key TEXT,
    deleted_at TIMESTAMPTZ
);
CREATE INDEX nodes_tree ON nodes USING gist(path);
CREATE TABLE translations (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    node_id UUID NOT NULL REFERENCES nodes(id),
    language_id SMALLINT NOT NULL REFERENCES languages(id),
    current_version_id UUID,
    search_vector TSVECTOR NOT NULL DEFAULT ''::tsvector,
    UNIQUE(node_id,language_id)
);
CREATE INDEX translations_search ON translations USING gin(search_vector);
CREATE TABLE versions (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    translation_id UUID NOT NULL REFERENCES translations(id),
    title VARCHAR(250) NOT NULL CHECK (length(trim(title))>0),
    markdown TEXT NOT NULL,
    author_id UUID NOT NULL,
    created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE INDEX versions_history ON versions(translation_id,created_at DESC,id DESC);
CREATE VIEW published_nodes AS
SELECT n.id,n.slug,n.path,n.background_key,
    (SELECT a.background_key FROM nodes a WHERE a.path @> n.path AND a.deleted_at IS NULL AND a.background_key IS NOT NULL ORDER BY nlevel(a.path) DESC LIMIT 1) AS effective_background_key,
    COALESCE((SELECT jsonb_agg(jsonb_build_object('code',l.code,'name',l.name,'title',v.title,'translation_id',t.id,'version_id',v.id) ORDER BY l.code) FROM translations t JOIN languages l ON l.id=t.language_id JOIN versions v ON v.id=t.current_version_id WHERE t.node_id=n.id),'[]'::jsonb) AS available_translations
FROM nodes n WHERE n.deleted_at IS NULL;
ALTER TABLE translations ADD CONSTRAINT translations_current_version FOREIGN KEY(current_version_id) REFERENCES versions(id) DEFERRABLE INITIALLY DEFERRED;
CREATE FUNCTION recompute_translation_search() RETURNS TRIGGER LANGUAGE plpgsql AS $function$
DECLARE configuration REGCONFIG;
current_title TEXT;
current_text TEXT;
owner_id UUID;
BEGIN
    IF NEW.current_version_id IS NULL THEN
        NEW.search_vector := ''::tsvector;
        RETURN NEW;
    END IF;
    SELECT search_config INTO STRICT configuration FROM languages WHERE id=NEW.language_id;
    SELECT title,markdown,translation_id INTO STRICT current_title,current_text,owner_id FROM versions WHERE id=NEW.current_version_id;
    IF owner_id<>NEW.id THEN RAISE EXCEPTION 'current_version_belongs_to_another_translation'; END IF;
    NEW.search_vector := setweight(to_tsvector(configuration,current_title),'A') || setweight(to_tsvector(configuration,current_text),'B');
    RETURN NEW;
END;
$function$;
CREATE TRIGGER translations_search_changed BEFORE INSERT OR UPDATE ON translations FOR EACH ROW EXECUTE FUNCTION recompute_translation_search();
CREATE FUNCTION preserve_published_version() RETURNS TRIGGER LANGUAGE plpgsql AS $function$
BEGIN
    RAISE EXCEPTION 'published_versions_are_immutable';
END;
$function$;
CREATE TRIGGER versions_immutable BEFORE UPDATE OR DELETE ON versions FOR EACH ROW EXECUTE FUNCTION preserve_published_version();
CREATE FUNCTION preserve_node_slug() RETURNS TRIGGER LANGUAGE plpgsql AS $function$
BEGIN
    IF NEW.slug<>OLD.slug THEN RAISE EXCEPTION 'published_slug_is_immutable'; END IF;
    RETURN NEW;
END;
$function$;
CREATE TRIGGER nodes_slug_immutable BEFORE UPDATE OF slug ON nodes FOR EACH ROW EXECUTE FUNCTION preserve_node_slug();
CREATE FUNCTION move_node_branch(moving_id UUID,parent_id UUID) RETURNS VOID LANGUAGE plpgsql AS $function$
DECLARE previous_path LTREE;
parent_path LTREE;
next_path LTREE;
BEGIN
    PERFORM pg_advisory_xact_lock(418026);
    SELECT path INTO previous_path FROM nodes WHERE id=moving_id AND deleted_at IS NULL FOR UPDATE;
    IF previous_path IS NULL THEN RAISE EXCEPTION 'node_not_found'; END IF;
    IF parent_id IS NULL THEN
        next_path := subpath(previous_path,-1);
    ELSE
        SELECT path INTO parent_path FROM nodes WHERE id=parent_id AND deleted_at IS NULL FOR UPDATE;
        IF parent_path IS NULL THEN RAISE EXCEPTION 'parent_not_found'; END IF;
        IF parent_path <@ previous_path THEN RAISE EXCEPTION 'cannot_move_into_descendant'; END IF;
        next_path := parent_path || subpath(previous_path,-1);
    END IF;
    UPDATE nodes SET path=CASE WHEN path=previous_path THEN next_path ELSE next_path || subpath(path,nlevel(previous_path)) END WHERE path <@ previous_path;
END;
$function$;
CREATE FUNCTION soft_delete_node(deleting_id UUID) RETURNS VOID LANGUAGE plpgsql AS $function$
DECLARE deleting_path LTREE;
BEGIN
    PERFORM pg_advisory_xact_lock(418026);
    SELECT path INTO deleting_path FROM nodes WHERE id=deleting_id AND deleted_at IS NULL FOR UPDATE;
    IF deleting_path IS NULL THEN RAISE EXCEPTION 'node_not_found'; END IF;
    IF EXISTS(SELECT 1 FROM nodes WHERE path <@ deleting_path AND id<>deleting_id AND deleted_at IS NULL) THEN RAISE EXCEPTION 'node_has_children'; END IF;
    UPDATE nodes SET deleted_at=now() WHERE id=deleting_id;
END;
$function$;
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
