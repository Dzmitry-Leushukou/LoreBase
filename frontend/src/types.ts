export interface User {
  id: string;
  login: string;
  role: string;
  banned: boolean;
  avatar_url?: string;
  avatar?: string;
}
export interface Session {
  access_token: string;
  refresh_token: string;
  user: User;
}
export interface Node {
  id: string;
  slug: string;
  title: string;
  path: string;
  languages: string[];
  available_languages?: string[];
  breadcrumbs: Node[];
  background_url?: string;
  has_own_background?: boolean;
  background_image?: string;
}
export interface Article {
  id: string;
  translation_id: string;
  node_id: string;
  slug: string;
  language: string;
  title: string;
  markdown: string;
  created_at: string;
  author_id: string;
}
export interface Version {
  id: string;
  title: string;
  markdown: string;
  created_at: string;
  author_id: string;
}
export interface Line {
  operation: string;
  text: string;
}
export interface Diff {
  lines: Line[];
}
export interface Proposal {
  id: string;
  type: string;
  status: string;
  title: string | null;
  new_text: string | null;
  slug: string | null;
  node_slug: string | null;
  language: string;
  translation_id: string | null;
  base_version_id: string | null;
  node_id: string | null;
  target_parent_id: string | null;
  parent_slug: string | null;
  author_id: string;
  moderator_id: string | null;
  lease_until: string | null;
  created_at: string;
  resolution_reason: string | null;
  background_changed?: boolean;
  background_image_id?: string | null;
  diff: Line[];
  images: { id: string; url: string; public_url: string; format: string }[];
}
export interface Comment {
  id: string;
  translation_id: string;
  parent_id: string | null;
  author_id: string;
  text: string | null;
  deleted: boolean;
  has_replies: boolean;
  created_at: string;
  edited_at: string | null;
}
export interface Report {
  target_details?: {
    slug?: string;
    title?: string;
    titles?: Record<string, string>;
    text?: string;
    author_id?: string;
    deleted?: boolean;
    article?: { slug: string; language: string; title?: string };
  };
  id: string;
  type: string;
  status: string;
  target_id: string;
  reporter_id: string;
  reason: string;
  moderator_id: string | null;
  lease_until: string | null;
  created_at: string;
  resolution_reason: string | null;
}
export interface Notification {
  id: string;
  type: string;
  object_id: string;
  read: boolean;
  created_at: string;
  data: Record<string, unknown>;
}
export interface Audit {
  event_id: string;
  actor_id: string;
  action: string;
  target: string;
  occurred_at: string;
  data: Record<string, unknown>;
}
export interface Batch<T> {
  items: T[];
  next_cursor: string | null;
}
