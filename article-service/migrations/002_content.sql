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
