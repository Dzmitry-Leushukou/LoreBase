CREATE TABLE comments (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    translation_id UUID NOT NULL,
    parent_id UUID REFERENCES comments(id),
    author_id UUID NOT NULL,
    text TEXT NOT NULL CHECK(length(trim(text))>0),
    created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    edited_at TIMESTAMPTZ,
    deleted_at TIMESTAMPTZ,
    CHECK(parent_id IS NULL OR parent_id<>id)
);
CREATE INDEX comments_thread ON comments(translation_id,parent_id,created_at,id);
CREATE INDEX comments_parent ON comments(parent_id,created_at,id);
