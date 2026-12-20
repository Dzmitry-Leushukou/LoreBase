import { useEffect, useRef, useState } from "react";
import { Link, useParams } from "react-router-dom";
import { MessageCircle, Reply, Trash2, Pencil } from "lucide-react";
import { api } from "./api";
import { useAuth } from "./App";
import { useI18n } from "./i18n";
import {
  DateText,
  Empty,
  ErrorMessage,
  Loading,
  prevent,
  Submit,
  useAction,
  useLive,
  LoadMore,
  UserAvatar,
  UserName,
} from "./ui";
import type { Batch, Comment } from "./types";
export function Discussion({ translation }: { translation: string }) {
  const { t } = useI18n(),
    { session } = useAuth(),
    [posted, setPosted] = useState<Comment[]>([]),
    [text, setText] = useState("");
  const action = useAction();
  return (
    <section className="discussion">
      <div className="section-heading">
        <div>
          <h2>{t("comments")}</h2>
          <p>{t("commentsDescription")}</p>
        </div>
        <MessageCircle size={24} />
      </div>
      {session ? (
        <form
          onSubmit={prevent(
            () =>
              void action.run(async () => {
                const created = await api<Comment>(
                  "/translations/" + translation + "/comments",
                  "POST",
                  { text },
                );
                setText("");
                setPosted((previous) => [...previous, created]);
              }),
          )}
        >
          <textarea
            aria-label={t("comment")}
            placeholder={t("commentPlaceholder")}
            value={text}
            onChange={(e) => setText(e.target.value)}
            required
            maxLength={20000}
          />
          <ErrorMessage error={action.error} />
          <Submit busy={action.busy}>{t("postComment")}</Submit>
        </form>
      ) : (
        <Link className="text-link" to="/login">
          {t("signInRequired")}
        </Link>
      )}
      <CommentBatch translation={translation} added={posted} />
    </section>
  );
}
function CommentBatch({
  translation,
  parent,
  revision = 0,
  added = [],
}: {
  translation: string;
  parent?: string;
  revision?: number;
  added?: Comment[];
}) {
  const { t } = useI18n(),
    [items, setItems] = useState<Comment[]>([]),
    [cursor, setCursor] = useState<string | null>(null),
    [loaded, setLoaded] = useState(false);
  const action = useAction(),
    path = parent
      ? "/comments/" + parent + "/replies"
      : "/translations/" + translation + "/comments",
    size = parent ? 3 : 10;
  async function load(after?: string) {
    await action.run(async () => {
      const result = await api<Batch<Comment>>(
        path + "?limit=" + size + (after ? "&after=" + after : ""),
      );
      setItems((previous) =>
        after ? [...previous, ...result.items] : result.items,
      );
      setCursor(result.next_cursor);
      setLoaded(true);
    });
  }
  useEffect(() => {
    void load();
  }, [translation, parent, revision]);
  const syncing = useRef(false);
  async function sync() {
    const updated: Comment[] = [];
    let after: string | null = null;
    do {
      const batch: Batch<Comment> = await api<Batch<Comment>>(
        path + "?limit=" + size + (after ? "&after=" + after : ""),
      );
      updated.push(...batch.items);
      after = batch.next_cursor;
    } while (after && updated.length < items.length);
    setItems(updated);
    setCursor(after);
  }
  useLive(() => {
    if (!loaded || action.busy || syncing.current) return;
    syncing.current = true;
    void sync()
      .catch(() => undefined)
      .finally(() => {
        syncing.current = false;
      });
  });
  return (
    <>
      <ErrorMessage error={action.error} />
      {!loaded && action.busy ? (
        <Loading />
      ) : (
        <div className="comment-list">
          {[
            ...items,
            ...added.filter(
              (extra) => !items.some((item) => item.id === extra.id),
            ),
          ].map((item) => (
            <CommentItem key={item.id} item={item} refresh={sync} />
          ))}
        </div>
      )}
      {loaded && !items.length && !added.length && !parent && (
        <Empty text="noComments" />
      )}
      {cursor && loaded && (
        <LoadMore
          onMore={() => load(cursor)}
          busy={action.busy}
          count={items.length}
          label={parent ? "moreReplies" : "more"}
          auto={!parent}
        />
      )}
    </>
  );
}
function CommentItem({
  item,
  refresh,
}: {
  item: Comment;
  refresh: () => Promise<void>;
}) {
  const { t } = useI18n(),
    { session } = useAuth(),
    [replies, setReplies] = useState(false),
    [reply, setReply] = useState(false),
    [edit, setEdit] = useState(false),
    [text, setText] = useState(item.text || ""),
    [replyText, setReplyText] = useState(""),
    [revision, setRevision] = useState(0),
    [confirm, setConfirm] = useState(false);
  const action = useAction(),
    own = session?.user.id === item.author_id,
    { slug = "" } = useParams(),
    moderator =
      session &&
      ["moderator", "admin", "superadmin"].includes(session.user.role);
  return (
    <article className="comment-item">
      <UserAvatar className="comment-avatar" id={item.author_id} />
      <div className="comment-content">
        <div className="comment-meta">
          <Link to={"/profile/" + item.author_id}>
            <UserName id={item.author_id} />
          </Link>
          <DateText value={item.created_at} />
          {item.edited_at && !item.deleted && (
            <span className="comment-edited">{t("editedMark")}</span>
          )}
        </div>
        {edit ? (
          <form
            onSubmit={prevent(
              () =>
                void action.run(async () => {
                  await api("/comments/" + item.id, "PATCH", { text });
                  setEdit(false);
                  await refresh();
                }),
            )}
          >
            <textarea
              aria-label={t("comment")}
              value={text}
              onChange={(e) => setText(e.target.value)}
              autoFocus
              required
            />
            <div className="row">
              <Submit busy={action.busy}>{t("save")}</Submit>
              <button
                type="button"
                className="button secondary"
                onClick={() => setEdit(false)}
              >
                {t("cancel")}
              </button>
            </div>
          </form>
        ) : (
          <p className={item.deleted ? "deleted" : ""}>
            {item.deleted ? t("deletedComment") : item.text}
          </p>
        )}
        <ErrorMessage error={action.error} />
        {!item.deleted && !edit && (
          <div className="comment-actions">
            {session && (
              <button onClick={() => setReply(!reply)}>
                <Reply size={14} />
                {t("reply")}
              </button>
            )}
            {own && (
              <button onClick={() => setEdit(!edit)}>
                <Pencil size={13} />
                {t("editComment")}
              </button>
            )}
            {(own || moderator) && (
              <button onClick={() => setConfirm(!confirm)}>
                <Trash2 size={13} />
                {t("remove")}
              </button>
            )}
            {session && !own && (
              <Link
                to={
                  "/report?type=comment&target=" +
                  item.id +
                  "&slug=" +
                  encodeURIComponent(slug) +
                  "&author=" +
                  item.author_id
                }
              >
                {t("reportComment")}
              </Link>
            )}
          </div>
        )}
        {confirm && (
          <div className="notice">
            <p>{t("confirmDelete")}</p>
            <button
              className="button danger"
              onClick={() =>
                void action.run(async () => {
                  await api("/comments/" + item.id, "DELETE");
                  setConfirm(false);
                  await refresh();
                })
              }
            >
              {t("confirm")}
            </button>
            <button
              className="button secondary"
              onClick={() => setConfirm(false)}
            >
              {t("cancel")}
            </button>
          </div>
        )}
        {reply && (
          <form
            onSubmit={prevent(
              () =>
                void action.run(async () => {
                  await api(
                    "/translations/" + item.translation_id + "/comments",
                    "POST",
                    { text: replyText, parent_id: item.id },
                  );
                  setReplyText("");
                  setReply(false);
                  setReplies(true);
                  setRevision((x) => x + 1);
                  await refresh();
                }),
            )}
          >
            <textarea
              aria-label={t("reply")}
              value={replyText}
              onChange={(e) => setReplyText(e.target.value)}
              autoFocus
              required
            />
            <Submit busy={action.busy}>{t("postReply")}</Submit>
          </form>
        )}
        {(item.has_replies || replies) && (
          <button
            className="replies-button"
            aria-expanded={replies}
            onClick={() => setReplies(!replies)}
          >
            <MessageCircle size={14} />
            {t(replies ? "hideReplies" : "viewReplies")}
          </button>
        )}
        {replies && (
          <div className="replies">
            <CommentBatch
              translation={item.translation_id}
              parent={item.id}
              revision={revision}
            />
          </div>
        )}
      </div>
    </article>
  );
}
