import { useEffect, useState } from "react";
import type { ReactNode, FormEvent } from "react";
import { Link } from "react-router-dom";
import ReactMarkdown from "react-markdown";
import remarkGfm from "remark-gfm";
import {
  ArrowRight,
  ChevronRight,
  LoaderCircle,
  AlertCircle,
  CheckCircle2,
} from "lucide-react";
import { api, ApiError } from "./api";
import { useI18n } from "./i18n";
import { parseDate } from "./date";
import type { Batch, Diff, Line, Node } from "./types";
export function useData<T>(path: string | null) {
  const [data, setData] = useState<T | null>(null),
    [error, setError] = useState<unknown>(null),
    [loading, setLoading] = useState(true),
    [revision, setRevision] = useState(0);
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
  return { busy, error, success, setSuccess, run };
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
}: {
  error: unknown;
  retry?: () => void;
}) {
  const { t } = useI18n();
  if (!error) return null;
  return (
    <div className="notice error" role="alert">
      <AlertCircle size={18} />
      <span>
        {t(error instanceof ApiError ? error.code : "unexpectedError")}
      </span>
      {retry && <button onClick={retry}>{t("retry")}</button>}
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
  return <span className={"badge " + value}>{t(value)}</span>;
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
export function DiffView({ value }: { value: Diff | Line[] }) {
  const { t } = useI18n();
  const lines = Array.isArray(value) ? value : value.lines;
  return (
    <div className="diff" aria-label={t("diff")}>
      {lines?.length ? (
        lines.map((line, index) => (
          <div key={index} className={"diff-line " + line.operation}>
            <span aria-label={t(line.operation)}>
              {line.operation === "insert"
                ? "+"
                : line.operation === "delete"
                  ? "−"
                  : " "}
            </span>
            <code>{line.text || " "}</code>
          </div>
        ))
      ) : (
        <Empty text="noChanges" />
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
  const { t } = useI18n();
  useEffect(() => {
    let alive = true;
    async function load() {
      const result: Node[] = [];
      async function visit(path: string) {
        const batch = await api<Batch<Node>>(path);
        for (const node of batch.items) {
          if (node.id === exclude) continue;
          result.push(node);
          await visit("/nodes/" + node.slug + "/children");
        }
      }
      await visit("/nodes");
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
  }, [exclude]);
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
