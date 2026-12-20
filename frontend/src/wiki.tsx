import { useEffect, useState } from "react";
import {
  Link,
  useLocation,
  useParams,
  useSearchParams,
} from "react-router-dom";
import {
  ArrowRight,
  ArrowUpRight,
  BookOpen,
  ChevronRight,
  Clock3,
  Feather,
  Globe2,
  Map,
  Search as SearchIcon,
} from "lucide-react";
import { api, ApiError } from "./api";
import { useI18n } from "./i18n";
import { useAuth } from "./App";
import {
  Badge,
  DateText,
  LoadMore,
  DiffView,
  Empty,
  ErrorMessage,
  Field,
  Loading,
  Markdown,
  NodeCards,
  NodePicker,
  PageHeading,
  prevent,
  useAction,
  useData,
  UserName,
} from "./ui";
import type { Article, Batch, Diff, Node, Version } from "./types";
import { Discussion } from "./discussion";
export function Home() {
  const { t, language } = useI18n(),
    roots = useData<Batch<Node>>("/nodes?lang=" + language);
  return (
    <>
      <section className="home-hero">
        <div className="hero-copy">
          <div className="eyebrow">{t("homeEyebrow")}</div>
          <h1>{t("homeTitle")}</h1>
          <p>{t("homeDescription")}</p>
          <a className="button primary" href="#worlds">
            {t("browseWorlds")}
            <ArrowRight size={18} />
          </a>
          <Link className="hero-secondary" to="/edit?type=new_root">
            {t("createUniverse")}
            <ArrowUpRight size={16} />
          </Link>
        </div>
        <div className="atlas-art" aria-hidden="true">
          <div className="orbit one" />
          <div className="orbit two" />
          <div className="mountain back" />
          <div className="mountain middle" />
          <div className="mountain front" />
        </div>
      </section>
      <section id="worlds">
        <div className="section-heading">
          <div>
            <div className="eyebrow">{t("featured")}</div>
            <h2>{t("worldsHeading")}</h2>
            <p>{t("worldsDescription")}</p>
          </div>
          <Globe2 size={29} />
        </div>
        {roots.loading ? (
          <Loading />
        ) : (
          <ErrorMessage error={roots.error} retry={roots.reload} />
        )}
        <div className="world-grid">
          {roots.data?.items.map((world, index) => (
            <Link
              key={world.id}
              className={"world-card world-" + (index % 3)}
              to={
                "/wiki/" +
                world.slug +
                "/" +
                (world.available_languages?.includes(language) ||
                !world.available_languages?.length
                  ? language
                  : world.available_languages[0])
              }
            >
              <div
                className={
                  "world-art" + (world.background_url ? " with-image" : "")
                }
                style={
                  world.background_url
                    ? { backgroundImage: `url("${world.background_url}")` }
                    : undefined
                }
                aria-hidden="true"
              >
                <span className="world-number">
                  {String(index + 1).padStart(2, "0")}
                </span>
                {!world.background_url && (
                  <>
                    <div className="world-sun" />
                    <div className="world-mountain far" />
                    <div className="world-mountain near" />
                  </>
                )}
                <BookOpen size={28} />
              </div>
              <div className="world-copy">
                <div className="eyebrow">{t("world")}</div>
                <h3>{world.title || world.slug}</h3>
                <span>
                  {t("exploreWorld")}
                  <ArrowUpRight size={19} />
                </span>
              </div>
            </Link>
          ))}
        </div>
        {roots.data && !roots.data.items.length && <Empty text="noUniverses" />}
      </section>
      <section className="community-banner">
        <div className="community-icon">
          <Feather size={34} />
        </div>
        <div>
          <h2>{t("communityTitle")}</h2>
          <p>{t("communityDescription")}</p>
        </div>
        <Link className="button secondary" to="/edit?type=new_root">
          {t("createUniverse")}
          <ArrowRight size={17} />
        </Link>
      </section>
    </>
  );
}
export function Wiki() {
  const { slug = "", lang = "en" } = useParams(),
    { t } = useI18n(),
    { session } = useAuth();
  const node = useData<Node>("/nodes/" + slug + "?lang=" + lang),
    article = useData<Article>("/nodes/" + slug + "/translations/" + lang),
    children = useData<Batch<Node>>(
      "/nodes/" + slug + "/children?lang=" + lang,
    );
  const missing =
    article.error instanceof ApiError &&
    article.error.code === "translation_not_available";
  const { hash } = useLocation(),
    opened = hash === "#discussion" ? "discussion" : "read";
  const [tab, setTab] = useState(opened);
  useEffect(() => setTab(opened), [slug, lang, opened]);
  if (node.loading) return <Loading />;
  if (node.error)
    return <ErrorMessage error={node.error} retry={node.reload} />;
  if (!node.data) return null;
  const value = node.data,
    languages = value.available_languages || value.languages || [];
  return (
    <div
      className="wiki-layout"
      style={
        value.background_url
          ? {
              backgroundImage: `linear-gradient(#f7f8f4e8,#f7f8f4f5),url("${value.background_url}")`,
              backgroundSize: "cover",
              backgroundPosition: "center",
              borderRadius: 10,
              padding: 18,
            }
          : undefined
      }
    >
      <div className="wiki-main">
        <nav className="breadcrumbs" aria-label={t("breadcrumbs")}>
          <Link to="/">{t("universes")}</Link>
          {value.breadcrumbs?.map((crumb) => (
            <span key={crumb.id}>
              <ChevronRight size={13} />
              <Link to={"/wiki/" + crumb.slug + "/" + lang}>
                {crumb.title || crumb.slug}
              </Link>
            </span>
          ))}
        </nav>
        <div className="article-heading">
          <div className="eyebrow">
            {t((value.breadcrumbs?.length ?? 0) > 1 ? "article" : "world")}
          </div>
          <div className="title-row">
            <h1>{article.data?.title || value.title || slug}</h1>
            <div
              className="article-languages"
              aria-label={t("articleLanguage")}
            >
              {["en", "ru"].map((language) => (
                <Link
                  className={lang === language ? "active" : ""}
                  key={language}
                  to={"/wiki/" + slug + "/" + language}
                >
                  {t(language)}
                </Link>
              ))}
            </div>
          </div>
          {article.data && (
            <div className="article-meta">
              <Clock3 size={14} />
              <DateText value={article.data.created_at} />
              <span>·</span>
              <Link to={"/profile/" + article.data.author_id}>
                {t("author")} <UserName id={article.data.author_id} />
              </Link>
            </div>
          )}
        </div>
        <div className="article-toolbar">
          <div className="tabs">
            <button
              className={tab === "read" ? "active" : ""}
              onClick={() => setTab("read")}
            >
              {t("read")}
            </button>
            <button
              className={tab === "discussion" ? "active" : ""}
              onClick={() => setTab("discussion")}
            >
              {t("discussion")}
            </button>
            <Link to={"/history/" + slug + "/" + lang}>{t("history")}</Link>
          </div>
          <Link
            className="button secondary compact"
            to={
              "/edit?type=" +
              (article.data ? "text_change" : "new_translation") +
              "&slug=" +
              slug +
              "&lang=" +
              lang
            }
          >
            <Feather size={15} />
            {t("edit")}
          </Link>
        </div>
        {article.loading ? (
          <Loading />
        ) : missing ? (
          <div className="missing">
            <Globe2 size={32} />
            <h2>{t("missingTranslation")}</h2>
            <p>{t("availableLanguages")}</p>
            <div className="row">
              {languages.map((language) => (
                <Link
                  className="button secondary"
                  key={language}
                  to={"/wiki/" + slug + "/" + language}
                >
                  {t(language)}
                </Link>
              ))}
            </div>
            <Link
              className="text-link"
              to={"/edit?type=new_translation&slug=" + slug + "&lang=" + lang}
            >
              {t("newTranslation")}
              <ArrowRight size={16} />
            </Link>
          </div>
        ) : article.error ? (
          <ErrorMessage error={article.error} />
        ) : article.data && tab === "read" ? (
          <>
            <div className="article-body">
              <Markdown
                text={article.data.markdown.replace(/^\s*#\s[^\n]*\n?/, "")}
                language={lang}
              />
            </div>
            {children.loading ? (
              <Loading />
            ) : (
              <>
                {children.data && children.data.items.length > 0 && (
                  <>
                    <h2>{t("children")}</h2>
                    <NodeCards nodes={children.data.items} language={lang} />
                  </>
                )}
              </>
            )}
          </>
        ) : (
          article.data && (
            <Discussion translation={article.data.translation_id} />
          )
        )}
      </div>
      <aside className="wiki-aside">
        <div className="aside-card">
          <div className="eyebrow">
            <Map size={16} />
            {t("contents")}
          </div>
          <WikiTree value={value} lang={lang} />
        </div>
        <div className="aside-card contribute">
          <Feather size={21} />
          <h3>{t("contribute")}</h3>
          <Link to={"/edit?type=new_article&parent=" + value.id}>
            {t("newArticle")}
            <ChevronRight size={15} />
          </Link>
          {languages.length < 2 && (
            <Link
              to={
                "/edit?type=new_translation&slug=" +
                slug +
                "&lang=" +
                (languages.includes("en") ? "ru" : "en")
              }
            >
              {t("newTranslation")}
              <ChevronRight size={15} />
            </Link>
          )}
          <Link to={"/edit?type=move&slug=" + slug}>
            {t("move")}
            <ChevronRight size={15} />
          </Link>
          <Link
            to={
              "/report?type=node_deletion&target=" + value.id + "&slug=" + slug
            }
          >
            {t("requestDeletion")}
            <ChevronRight size={15} />
          </Link>
          <Link
            to={"/report?type=article&target=" + value.id + "&slug=" + slug}
          >
            {t("reportArticle")}
            <ChevronRight size={15} />
          </Link>
        </div>
        {session && <div className="aside-note">{t("editorDescription")}</div>}
      </aside>
    </div>
  );
}
import { TreeBranch } from "./ui";
function WikiTree({ value, lang }: { value: Node; lang: string }) {
  const roots = useData<Batch<Node>>("/nodes?lang=" + lang);
  return roots.loading ? (
    <Loading />
  ) : (
    <ul className="tree">
      {roots.data?.items.map((root) => (
        <TreeBranch
          key={root.id}
          node={root}
          current={value.slug}
          currentPath={value.path}
          language={lang}
        />
      ))}
    </ul>
  );
}
export function History() {
  const { slug = "", lang = "en" } = useParams(),
    { t } = useI18n();
  const [items, setItems] = useState<Version[]>([]),
    [cursor, setCursor] = useState<string | null>(null),
    [from, setFrom] = useState(""),
    [to, setTo] = useState(""),
    [diff, setDiff] = useState<Diff | null>(null);
  const action = useAction();
  useEffect(() => {
    setItems([]);
    void action.run(async () => {
      const result = await api<Batch<Version>>(
        "/nodes/" + slug + "/translations/" + lang + "/history",
      );
      setItems(result.items);
      setCursor(result.next_cursor);
      setTo(result.items[0]?.id || "");
      setFrom(result.items[1]?.id || "");
    });
  }, [slug, lang]);
  const order = (id: string) => items.findIndex((item) => item.id === id),
    older = order(from) >= order(to) ? from : to,
    newer = older === from ? to : from,
    olderVersion = items.find((item) => item.id === older),
    newerVersion = items.find((item) => item.id === newer);
  const compare = useAction();
  useEffect(() => {
    setDiff(null);
    if (!older || !newer || older === newer) return;
    void compare.run(async () => {
      setDiff(await api<Diff>("/diff?from=" + older + "&to=" + newer));
    });
  }, [older, newer]);
  return (
    <>
      <PageHeading title="history" description="historyDescription" />
      <Link className="back-link" to={"/wiki/" + slug + "/" + lang}>
        ← {t("read")}
      </Link>
      <ErrorMessage error={action.error} />
      {action.busy && <Loading />}
      <div className="panel">
        <div className="history-list">
          {items.map((version) => (
            <div className="history-item" key={version.id}>
              <div className="version-dot" />
              <div>
                <h3>{version.title}</h3>
                <DateText value={version.created_at} />
                <Link to={"/profile/" + version.author_id}>
                  {t("author")} <UserName id={version.author_id} />
                </Link>
              </div>
              <div className="version-picks">
                <label>
                  <input
                    type="radio"
                    name="from"
                    aria-label={t("older") + " " + version.id.slice(0, 8)}
                    checked={from === version.id}
                    onChange={() => setFrom(version.id)}
                  />
                  {t("older")}
                </label>
                <label>
                  <input
                    type="radio"
                    name="to"
                    aria-label={t("newer") + " " + version.id.slice(0, 8)}
                    checked={to === version.id}
                    onChange={() => setTo(version.id)}
                  />
                  {t("newer")}
                </label>
              </div>
            </div>
          ))}
        </div>
        {cursor && (
          <LoadMore
            busy={action.busy}
            count={items.length}
            onMore={() =>
              action.run(async () => {
                const result = await api<Batch<Version>>(
                  "/nodes/" +
                    slug +
                    "/translations/" +
                    lang +
                    "/history?before=" +
                    cursor,
                );
                setItems((current) => [...current, ...result.items]);
                setCursor(result.next_cursor);
              })
            }
          />
        )}
      </div>
      {items.length > 1 && (
        <div className="panel compare-panel">
          <div className="compare-head">
            {[
              ["olderVersion", olderVersion],
              ["newerVersion", newerVersion],
            ].map(([label, version]) =>
              version && typeof version !== "string" ? (
                <div className="compare-side" key={label as string}>
                  <span className="eyebrow">{t(label as string)}</span>
                  <strong>{version.title}</strong>
                  <span className="muted">
                    <DateText value={version.created_at} /> ·{" "}
                    <UserName id={version.author_id} />
                  </span>
                </div>
              ) : null,
            )}
          </div>
          {older === newer ? (
            <p className="muted">{t("sameVersion")}</p>
          ) : compare.busy && !diff ? (
            <Loading />
          ) : (
            <>
              <ErrorMessage error={compare.error} />
              {diff && <DiffView value={diff} />}
            </>
          )}
        </div>
      )}
    </>
  );
}
interface SearchResult {
  slug: string;
  title: string;
  language: string;
  excerpt: string;
}
export function plainExcerpt(text: string) {
  return text
    .replace(/!\[[^\]]*\]\([^)]*\)/g, "")
    .replace(/\[([^\]]*)\]\([^)]*\)/g, "$1")
    .replace(/^\s*#{1,6}\s*/gm, "")
    .replace(/(\*+|__|`)/g, "")
    .replace(/^\s*[>*-]\s+/gm, "")
    .replace(/\[\[|\]\]/g, "")
    .replace(/(?:[a-z0-9-]|«\/?HL»)+\|(?=\S)/g, "")
    .replace(/(\s*\|\s*)+/g, " · ")
    .replace(/\s+/g, " ")
    .replace(/^· |· $/g, "")
    .trim();
}
export function SearchPage() {
  const { t } = useI18n(),
    [params, setParams] = useSearchParams();
  const requested = params.get("lang") || "";
  const [q, setQ] = useState(params.get("q") || ""),
    [language, setLanguage] = useState(requested),
    [branch, setBranch] = useState(params.get("branch") || "");
  const query = new URLSearchParams(params);
  query.delete("offset");
  if (!requested) query.delete("lang");
  const path = "/search?" + query.toString();
  const results = useData<Batch<SearchResult>>(path),
    [extra, setExtra] = useState<SearchResult[]>([]),
    [finished, setFinished] = useState(false),
    [moreBusy, setMoreBusy] = useState(false);
  useEffect(() => {
    setExtra([]);
    setFinished(false);
  }, [path]);
  const found = [...(results.data?.items || []), ...extra];
  async function more() {
    setMoreBusy(true);
    try {
      const next = await api<Batch<SearchResult>>(
        path + "&offset=" + found.length,
      );
      setExtra((current) => [...current, ...next.items]);
      if (next.items.length < 20) setFinished(true);
    } catch (error) {
      setFinished(true);
      window.dispatchEvent(new CustomEvent("lore.error", { detail: error }));
    } finally {
      setMoreBusy(false);
    }
  }
  useEffect(() => {
    setQ(params.get("q") || "");
    setLanguage(requested);
    setBranch(params.get("branch") || "");
  }, [params, requested]);
  return (
    <>
      <PageHeading title="searchHeading" description="searchDescription" />
      <form
        className="panel search-form"
        onSubmit={prevent(() =>
          setParams({
            q,
            ...(language ? { lang: language } : {}),
            ...(branch ? { branch } : {}),
          }),
        )}
      >
        <Field label="query">
          <div className="input-with-icon">
            <SearchIcon size={18} />
            <input
              value={q}
              onChange={(e) => setQ(e.target.value)}
              placeholder={t("searchPlaceholder")}
            />
          </div>
        </Field>
        <Field label="branch">
          <NodePicker
            value={branch}
            onChange={setBranch}
            bySlug
            allowRoot
            rootLabel="allBranches"
          />
        </Field>
        <Field label="articleLanguage">
          <select
            value={language}
            onChange={(e) => setLanguage(e.target.value)}
          >
            <option value="">{t("allLanguages")}</option>
            <option value="en">{t("en")}</option>
            <option value="ru">{t("ru")}</option>
          </select>
        </Field>
        <button className="button primary">{t("search")}</button>
      </form>
      {results.loading ? (
        <Loading />
      ) : (
        <ErrorMessage error={results.error} retry={results.reload} />
      )}
      <div className="search-results">
        {found.map((item) => (
          <Link
            key={item.slug + item.language}
            to={"/wiki/" + item.slug + "/" + item.language}
          >
            <div className="eyebrow">
              {t("article")} · {t(item.language)}
            </div>
            <h2>
              {item.title}
              <ArrowUpRight size={20} />
            </h2>
            <p>
              {("… " + plainExcerpt(item.excerpt) + " …")
                .split(/(«HL».*?«\/HL»)/g)
                .map((part, index) =>
                  part.startsWith("«HL»") ? (
                    <mark key={index}>{part.slice(4, -5)}</mark>
                  ) : (
                    part
                  ),
                )}
            </p>
          </Link>
        ))}
      </div>
      {results.data && !results.data.items.length && <Empty text="noResults" />}
      {results.data && results.data.items.length === 20 && !finished && (
        <LoadMore onMore={more} busy={moreBusy} count={found.length} />
      )}
    </>
  );
}
