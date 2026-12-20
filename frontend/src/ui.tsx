import { useEffect, useRef, useState } from "react";
import type { ReactNode, FormEvent } from "react";
import { Link } from "react-router-dom";
import ReactMarkdown, { defaultUrlTransform } from "react-markdown";
import remarkGfm from "remark-gfm";
import {
  ChevronDown,
  ArrowRight,
  ChevronRight,
  LoaderCircle,
  AlertCircle,
  CheckCircle2,
  X,
} from "lucide-react";
import { api, ApiError } from "./api";
import { useI18n } from "./i18n";
import { parseDate } from "./date";
import type { Batch, Diff, Line, Node, Report, User } from "./types";
const liveInterval = 30000;
export function useLive(callback: () => void, enabled = true) {
  const latest = useRef(callback);
  latest.current = callback;
  useEffect(() => {
    if (!enabled) return;
    const run = () => {
      if (document.visibilityState === "visible") latest.current();
    };
    const timer = window.setInterval(run, liveInterval);
    window.addEventListener("focus", run);
    document.addEventListener("visibilitychange", run);
    window.addEventListener("lore.refresh", run);
    window.addEventListener("lore.notification", run);
    return () => {
      window.clearInterval(timer);
      window.removeEventListener("focus", run);
      document.removeEventListener("visibilitychange", run);
      window.removeEventListener("lore.refresh", run);
      window.removeEventListener("lore.notification", run);
    };
  }, [enabled]);
}
export function useData<T>(
  path: string | null,
  {
    live = true,
    merge,
  }: { live?: boolean; merge?: (current: T, fresh: T) => T } = {},
) {
  const [data, setData] = useState<T | null>(null),
    [error, setError] = useState<unknown>(null),
    [loading, setLoading] = useState(true),
    [revision, setRevision] = useState(0);
  const syncing = useRef(false),
    snapshot = useRef<string | null>(null);
  useLive(() => {
    if (!path || syncing.current || loading) return;
    syncing.current = true;
    api<T>(path)
      .then((fresh) => {
        const text = JSON.stringify(fresh);
        if (text === snapshot.current) return;
        snapshot.current = text;
        setError(null);
        setData((current) =>
          current !== null && merge ? merge(current, fresh) : fresh,
        );
      })
      .catch(() => undefined)
      .finally(() => {
        syncing.current = false;
      });
  }, live && !!path);
  useEffect(() => {
    let active = true;
    setLoading(true);
    setError(null);
    setData(null);
    if (!path) {
      setLoading(false);
      return;
    }
    api<T>(path)
      .then((value) => {
        snapshot.current = JSON.stringify(value);
        if (active) setData(value);
      })
      .catch((value) => {
        if (active) setError(value);
      })
      .finally(() => {
        if (active) setLoading(false);
      });
    return () => {
      active = false;
    };
  }, [path, revision]);
  return {
    data,
    error,
    loading,
    reload: () => setRevision((x) => x + 1),
    setData,
  };
}
const users = new Map<string, Promise<User | null>>();
const userIdPattern =
  /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i;
function loadUser(id: string) {
  let request = users.get(id);
  if (!request) {
    request = api<User>("/users/" + id).catch(() => {
      users.delete(id);
      return null;
    });
    users.set(id, request);
  }
  return request;
}
function usePublicUser(id: string) {
  const [user, setUser] = useState<User | null>(null);
  useEffect(() => {
    let active = true;
    setUser(null);
    if (userIdPattern.test(id))
      void loadUser(id).then((value) => {
        if (active) setUser(value);
      });
    return () => {
      active = false;
    };
  }, [id]);
  return user;
}
const nodeTitles = new Map<string, Promise<string | null>>();
function loadNodeTitle(slug: string, language: string) {
  const key = slug + "/" + language;
  let request = nodeTitles.get(key);
  if (!request) {
    request = api<Node>("/nodes/" + slug + "?lang=" + language)
      .then((node) => node.title || null)
      .catch(() => {
        nodeTitles.delete(key);
        return null;
      });
    nodeTitles.set(key, request);
  }
  return request;
}
export function NodeName({
  slug,
  language,
}: {
  slug: string;
  language?: string | null;
}) {
  const { language: interfaceLanguage } = useI18n(),
    lang =
      language === "en" || language === "ru" ? language : interfaceLanguage;
  const [title, setTitle] = useState<string | null>(null);
  useEffect(() => {
    let active = true;
    void loadNodeTitle(slug, lang).then((value) => {
      if (active) setTitle(value);
    });
    return () => {
      active = false;
    };
  }, [slug, lang]);
  return <>{title || slug}</>;
}
export function UserName({ id }: { id: string }) {
  const user = usePublicUser(id);
  return <>{user?.login || id.slice(0, 8)}</>;
}
export function UserAvatar({
  id,
  className,
}: {
  id: string;
  className: string;
}) {
  const user = usePublicUser(id);
  const name = user?.login || id;
  return user?.avatar_url ? (
    <img className={className} src={user.avatar_url} alt="" />
  ) : (
    <div className={className}>{name.slice(0, 1).toUpperCase()}</div>
  );
}
export function useAction() {
  const [busy, setBusy] = useState(false),
    [error, setError] = useState<unknown>(null),
    [success, setSuccess] = useState("");
  async function run(work: () => Promise<void>) {
    if (busy) return;
    setBusy(true);
    setError(null);
    setSuccess("");
    try {
      await work();
    } catch (value) {
      setError(value);
    } finally {
      setBusy(false);
    }
  }
  function reset() {
    setError(null);
    setSuccess("");
  }
  return { busy, error, success, setSuccess, run, reset };
}
export function LoadMore({
  onMore,
  busy = false,
  count,
  label = "more",
  auto = true,
}: {
  onMore: () => unknown;
  busy?: boolean;
  count: number;
  label?: string;
  auto?: boolean;
}) {
  const { t } = useI18n(),
    sentinel = useRef<HTMLDivElement>(null),
    [visible, setVisible] = useState(false),
    [paused, setPaused] = useState(false),
    [running, setRunning] = useState(false),
    started = useRef<number | null>(null),
    stalled = useRef(false);
  const loading = busy || running;
  useEffect(() => {
    if (
      !auto ||
      !sentinel.current ||
      typeof IntersectionObserver === "undefined"
    )
      return;
    const observer = new IntersectionObserver(
      ([entry]) => setVisible(entry.isIntersecting),
      { rootMargin: "300px 0px" },
    );
    observer.observe(sentinel.current);
    return () => observer.disconnect();
  }, [auto]);
  useEffect(() => {
    if (started.current !== null && !loading) {
      if (count === started.current) {
        stalled.current = true;
        setPaused(true);
      }
      started.current = null;
    }
  }, [loading, count]);
  async function run() {
    if (loading) return;
    started.current = count;
    setRunning(true);
    try {
      await onMore();
    } finally {
      setRunning(false);
    }
  }
  useEffect(() => {
    if (auto && visible && !loading && !paused && !stalled.current) void run();
  }, [auto, visible, loading, paused, count]);
  return (
    <div className="load-more" ref={sentinel}>
      {loading ? (
        <span className="load-more-state">
          <LoaderCircle className="spin" size={16} />
          {t("loading")}
        </span>
      ) : (
        <button
          className="load-more-button"
          onClick={() => {
            stalled.current = false;
            setPaused(false);
            void run();
          }}
        >
          {t(label)}
          <ChevronDown size={15} />
        </button>
      )}
    </div>
  );
}
export function Loading() {
  const { t } = useI18n();
  return (
    <div className="state">
      <LoaderCircle className="spin" size={22} />
      <span>{t("loading")}</span>
    </div>
  );
}
export function ErrorMessage({
  error,
  retry,
  close,
}: {
  error: unknown;
  retry?: () => void;
  close?: () => void;
}) {
  const { t } = useI18n();
  if (!error) return null;
  return (
    <div className="notice error" role="alert">
      <AlertCircle size={18} />
      <span>
        {t(error instanceof ApiError ? error.code : "unexpectedError")}
      </span>
      {retry &&
        !(error instanceof ApiError && [403, 404].includes(error.status)) && (
          <button onClick={retry}>{t("retry")}</button>
        )}
      {close && (
        <button
          className="notice-close"
          onClick={close}
          aria-label={t("close")}
        >
          <X size={16} />
        </button>
      )}
    </div>
  );
}
export function Success({ message }: { message: string }) {
  const { t } = useI18n();
  return message ? (
    <div className="notice success" role="status">
      <CheckCircle2 size={18} />
      {t(message)}
    </div>
  ) : null;
}
export function Empty({ text }: { text: string }) {
  const { t } = useI18n();
  return <div className="empty">{t(text)}</div>;
}
export function PageHeading({
  eyebrow,
  title,
  description,
  children,
}: {
  eyebrow?: string;
  title: string;
  description?: string;
  children?: ReactNode;
}) {
  const { t } = useI18n();
  return (
    <div className="page-heading">
      {eyebrow && <div className="eyebrow">{t(eyebrow)}</div>}
      <h1>{t(title)}</h1>
      {description && <p>{t(description)}</p>}
      {children}
    </div>
  );
}
export function Field({
  label,
  children,
  hint,
}: {
  label: string;
  children: ReactNode;
  hint?: string;
}) {
  const { t } = useI18n();
  return (
    <label className="field">
      <span>{t(label)}</span>
      {children}
      {hint && <small>{t(hint)}</small>}
    </label>
  );
}
export function Badge({ value }: { value: string }) {
  const { t } = useI18n();
  return (
    <span className={"badge " + value}>
      {t(value === "move" ? "moveType" : value)}
    </span>
  );
}
export function DateText({ value }: { value: string }) {
  const { language } = useI18n();
  const date = parseDate(value);
  return (
    <time dateTime={value}>
      {Number.isNaN(date.getTime())
        ? value
        : date.toLocaleString(language, {
            dateStyle: "medium",
            timeStyle: "short",
          })}
    </time>
  );
}
export function Markdown({
  text,
  language = "en",
}: {
  text: string;
  language?: string;
}) {
  const source = text.replace(
    /\[\[([^\]|]+)(?:\|([^\]]+))?\]\]/g,
    (_all, slug, label) =>
      `[${label || slug}](/wiki/${encodeURIComponent(slug.trim())}/${language})`,
  );
  return (
    <div className="markdown">
      <ReactMarkdown
        remarkPlugins={[remarkGfm]}
        urlTransform={(url, key) =>
          key === "src" && url.startsWith("blob:")
            ? url
            : defaultUrlTransform(url)
        }
        components={{
          a: ({ href, children }) =>
            href?.startsWith("/wiki/") ? (
              <Link to={href}>{children}</Link>
            ) : (
              <a href={href} target="_blank" rel="noreferrer">
                {children}
              </a>
            ),
          img: ({ src, alt }) => (
            <img src={src} alt={alt || ""} loading="lazy" />
          ),
        }}
      >
        {source}
      </ReactMarkdown>
    </div>
  );
}
export function ReportTarget({ report }: { report: Report }) {
  const { t, language } = useI18n(),
    details = report.target_details;
  if (details?.article)
    return (
      <>
        {t("commentIn")}{" "}
        <Link
          className="text-link"
          to={"/wiki/" + details.article.slug + "/" + details.article.language}
        >
          {details.article.title || details.article.slug}
        </Link>
      </>
    );
  if (details?.slug)
    return (
      <>
        {t("targetArticle")}{" "}
        <Link
          className="text-link"
          to={
            "/wiki/" +
            details.slug +
            "/" +
            (details.titles?.[language] || !details.titles
              ? language
              : Object.keys(details.titles)[0] || language)
          }
        >
          {details.titles?.[language] || details.title || details.slug}
        </Link>
      </>
    );
  return <>{t("targetGone")}</>;
}
type Piece = { text: string; changed: boolean };
function tokens(text: string) {
  return text.match(/\s+|[\p{L}\p{N}_]+|[^\s\p{L}\p{N}_]/gu) || [];
}
function pieces(list: string[], keep: boolean[]) {
  const result: Piece[] = [];
  list.forEach((text, index) => {
    const changed = !keep[index] && text.trim() !== "";
    const last = result[result.length - 1];
    if (last && last.changed === changed) last.text += text;
    else result.push({ text, changed });
  });
  return result;
}
export function wordDiff(
  before: string,
  after: string,
): [Piece[], Piece[]] | null {
  const a = tokens(before),
    b = tokens(after);
  if (!a.length || !b.length || a.length * b.length > 400000) return null;
  const width = b.length + 1,
    table = new Int32Array((a.length + 1) * width);
  for (let i = a.length - 1; i >= 0; i--)
    for (let j = b.length - 1; j >= 0; j--)
      table[i * width + j] =
        a[i] === b[j]
          ? table[(i + 1) * width + j + 1] + 1
          : Math.max(table[(i + 1) * width + j], table[i * width + j + 1]);
  const keepA = new Array<boolean>(a.length).fill(false),
    keepB = new Array<boolean>(b.length).fill(false);
  let i = 0,
    j = 0,
    same = 0;
  while (i < a.length && j < b.length) {
    if (a[i] === b[j]) {
      keepA[i] = keepB[j] = true;
      if (a[i].trim()) same++;
      i++;
      j++;
    } else if (table[(i + 1) * width + j] >= table[i * width + j + 1]) i++;
    else j++;
  }
  const words = Math.max(
    a.filter((x) => x.trim()).length,
    b.filter((x) => x.trim()).length,
  );
  if (same / words < 0.35) return null;
  return [pieces(a, keepA), pieces(b, keepB)];
}
type Row =
  | { kind: "line"; operation: string; text: string; pieces?: Piece[] }
  | { kind: "gap"; id: number; count: number };
function rows(lines: Line[], open: Set<number>): Row[] {
  const clean = lines.map((line) => ({
    operation: line.operation,
    text: line.text.replace(/\r?\n$/, ""),
  }));
  const marked: Row[] = [];
  for (let index = 0; index < clean.length;) {
    if (clean[index].operation !== "delete") {
      marked.push({ kind: "line", ...clean[index] });
      index++;
      continue;
    }
    let end = index;
    while (end < clean.length && clean[end].operation === "delete") end++;
    let stop = end;
    while (stop < clean.length && clean[stop].operation === "insert") stop++;
    const removed = clean.slice(index, end),
      added = clean.slice(end, stop);
    const pairs = removed.map((line, k) =>
      added[k] && line.text.trim() && added[k].text.trim()
        ? wordDiff(line.text, added[k].text)
        : null,
    );
    removed.forEach((line, k) =>
      marked.push({ kind: "line", ...line, pieces: pairs[k]?.[0] }),
    );
    added.forEach((line, k) =>
      marked.push({ kind: "line", ...line, pieces: pairs[k]?.[1] }),
    );
    index = stop;
  }
  const context = 3,
    result: Row[] = [];
  for (let index = 0; index < marked.length;) {
    const row = marked[index];
    if (row.kind !== "line" || row.operation !== "equal") {
      result.push(row);
      index++;
      continue;
    }
    let end = index;
    while (
      end < marked.length &&
      (marked[end] as { operation?: string }).operation === "equal"
    )
      end++;
    const head = index === 0 ? 0 : context,
      tail = end === marked.length ? 0 : context;
    if (end - index > head + tail + 2 && !open.has(index)) {
      result.push(...marked.slice(index, index + head));
      result.push({ kind: "gap", id: index, count: end - index - head - tail });
      result.push(...marked.slice(end - tail, end));
    } else result.push(...marked.slice(index, end));
    index = end;
  }
  return result;
}
export function DiffView({ value }: { value: Diff | Line[] }) {
  const { t } = useI18n(),
    [open, setOpen] = useState<Set<number>>(new Set());
  const lines = (Array.isArray(value) ? value : value.lines) || [];
  useEffect(() => setOpen(new Set()), [value]);
  const added = lines.filter((line) => line.operation === "insert").length,
    removed = lines.filter((line) => line.operation === "delete").length;
  if (!added && !removed)
    return (
      <div className="diff" aria-label={t("diff")}>
        <Empty text="noChanges" />
      </div>
    );
  return (
    <div className="diff" aria-label={t("diff")}>
      <div className="diff-summary">
        <span className="diff-count insert">+{added}</span>
        <span className="diff-count delete">−{removed}</span>
        {t("changesSummary")
          .replace("{added}", String(added))
          .replace("{removed}", String(removed))}
        {open.size > 0 && (
          <button className="diff-toggle" onClick={() => setOpen(new Set())}>
            {t("hideUnchanged")}
          </button>
        )}
      </div>
      {rows(lines, open).map((row, index) =>
        row.kind === "gap" ? (
          <button
            key={"gap" + row.id}
            className="diff-gap"
            onClick={() => setOpen(new Set([...open, row.id]))}
          >
            {t("showUnchanged").replace("{count}", String(row.count))}
          </button>
        ) : (
          <div key={index} className={"diff-line " + row.operation}>
            <span aria-label={t(row.operation)}>
              {row.operation === "insert"
                ? "+"
                : row.operation === "delete"
                  ? "−"
                  : " "}
            </span>
            <code>
              {row.pieces
                ? row.pieces.map((piece, k) =>
                    piece.changed ? (
                      <mark key={k}>{piece.text}</mark>
                    ) : (
                      <span key={k}>{piece.text}</span>
                    ),
                  )
                : row.text || " "}
            </code>
          </div>
        ),
      )}
    </div>
  );
}
export function NodeCards({
  nodes,
  language = "en",
}: {
  nodes: Node[];
  language?: string;
}) {
  const { t } = useI18n();
  return (
    <div className="node-grid">
      {nodes.map((node) => (
        <Link
          className="node-card"
          key={node.id}
          to={"/wiki/" + node.slug + "/" + language}
        >
          <div className="eyebrow">{t("article")}</div>
          <h3>{node.title || node.slug}</h3>
          <ArrowRight size={19} />
        </Link>
      ))}
    </div>
  );
}
export function TreeBranch({
  node,
  current,
  currentPath,
  language,
}: {
  node: Node;
  current: string;
  currentPath: string;
  language: string;
}) {
  const ancestor =
    currentPath === node.path || currentPath.startsWith(node.path + ".");
  const [open, setOpen] = useState(ancestor),
    result = useData<Batch<Node>>(
      open ? "/nodes/" + node.slug + "/children?lang=" + language : null,
    );
  useEffect(() => {
    if (ancestor) setOpen(true);
  }, [ancestor]);
  return (
    <li>
      <div className={"tree-row " + (current === node.slug ? "selected" : "")}>
        <button
          className={"icon-button " + (open ? "expanded" : "")}
          aria-label={node.title || node.slug}
          aria-expanded={open}
          onClick={() => setOpen(!open)}
        >
          <ChevronRight size={14} />
        </button>
        <Link to={"/wiki/" + node.slug + "/" + language}>
          {node.title || node.slug}
        </Link>
      </div>
      {open && result.loading ? (
        <Loading />
      ) : (
        open &&
        result.data && (
          <ul>
            {result.data.items.map((child) => (
              <TreeBranch
                key={child.id}
                node={child}
                current={current}
                currentPath={currentPath}
                language={language}
              />
            ))}
          </ul>
        )
      )}
      {open && !!result.error && <ErrorMessage error={result.error} />}
    </li>
  );
}
export function NodePicker({
  value,
  onChange,
  allowRoot = false,
  exclude,
  bySlug = false,
  rootLabel,
}: {
  value: string;
  onChange: (value: string) => void;
  allowRoot?: boolean;
  exclude?: string;
  bySlug?: boolean;
  rootLabel?: string;
}) {
  const [nodes, setNodes] = useState<Node[]>([]),
    [loading, setLoading] = useState(true),
    [error, setError] = useState<unknown>(null);
  const { t, language } = useI18n();
  useEffect(() => {
    let alive = true;
    async function load() {
      const all = (await api<Batch<Node>>("/nodes?tree=1&lang=" + language))
        .items;
      const skipped = all.find((node) => node.id === exclude)?.path;
      const result = skipped
        ? all.filter(
            (node) =>
              node.path !== skipped && !node.path.startsWith(skipped + "."),
          )
        : all;
      if (alive) setNodes(result);
    }
    load()
      .catch(setError)
      .finally(() => {
        if (alive) setLoading(false);
      });
    return () => {
      alive = false;
    };
  }, [exclude, language]);
  return (
    <>
      <select
        value={value}
        onChange={(e) => onChange(e.target.value)}
        disabled={loading}
      >
        <option value="">
          {t(rootLabel || (allowRoot ? "rootOption" : "selectParent"))}
        </option>
        {nodes.map((node) => (
          <option key={node.id} value={bySlug ? node.slug : node.id}>
            {"　".repeat(Math.max(0, node.path.split(".").length - 1))}
            {node.title || node.slug}
          </option>
        ))}
      </select>
      <ErrorMessage error={error} />
    </>
  );
}
export function Submit({
  busy,
  children,
}: {
  busy: boolean;
  children: ReactNode;
}) {
  const { t } = useI18n();
  return (
    <button className="button primary" type="submit" disabled={busy}>
      {busy ? (
        <>
          <LoaderCircle className="spin" size={17} />
          {t("submitting")}
        </>
      ) : (
        children
      )}
    </button>
  );
}
export function prevent(work: () => void) {
  return (event: FormEvent) => {
    event.preventDefault();
    work();
  };
}
