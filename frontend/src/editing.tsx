import { useEffect, useState } from "react";
import {
  Link,
  useNavigate,
  useParams,
  useSearchParams,
} from "react-router-dom";
import { Check, Clock, Eye, ImagePlus, PenLine, Plus, X } from "lucide-react";
import { api, ApiError, imageFormat, upload } from "./api";
import { useAuth } from "./App";
import { useI18n } from "./i18n";
import { parseDate } from "./date";
import {
  Badge,
  DateText,
  DiffView,
  Empty,
  ErrorMessage,
  Field,
  Loading,
  Markdown,
  NodeName,
  NodePicker,
  ReportTarget,
  PageHeading,
  prevent,
  Submit,
  Success,
  useAction,
  useData,
  UserName,
} from "./ui";
import type { Article, Node, Proposal, Report } from "./types";
interface Attachment {
  id: string;
  file: File;
  preview: string;
  background: boolean;
  inline: boolean;
  uploaded?: boolean;
}
const transliteration: Record<string, string> = {
  а: "a",
  б: "b",
  в: "v",
  г: "g",
  д: "d",
  е: "e",
  ё: "e",
  ж: "zh",
  з: "z",
  и: "i",
  й: "i",
  к: "k",
  л: "l",
  м: "m",
  н: "n",
  о: "o",
  п: "p",
  р: "r",
  с: "s",
  т: "t",
  у: "u",
  ф: "f",
  х: "kh",
  ц: "ts",
  ч: "ch",
  ш: "sh",
  щ: "shch",
  ъ: "",
  ы: "y",
  ь: "",
  э: "e",
  ю: "iu",
  я: "ia",
};
function slugify(value: string) {
  return [...value.toLowerCase()]
    .map((letter) => transliteration[letter] ?? letter)
    .join("")
    .normalize("NFKD")
    .replace(/[\u0300-\u036f]/g, "")
    .replace(/[^a-z0-9]+/g, "-")
    .replace(/^-|-$/g, "");
}
export function Editor() {
  const [params] = useSearchParams(),
    { t, language: interfaceLanguage } = useI18n(),
    navigate = useNavigate();
  const type = params.get("type") || "text_change",
    nodeSlug = params.get("slug") || "",
    initialLanguage = params.get("lang") || interfaceLanguage;
  const [language, setLanguage] = useState(initialLanguage),
    [title, setTitle] = useState(""),
    [slug, setSlug] = useState(""),
    [slugEdited, setSlugEdited] = useState(false),
    [markdown, setMarkdown] = useState(""),
    [parent, setParent] = useState(params.get("parent") || ""),
    [attachments, setAttachments] = useState<Attachment[]>([]),
    [preview, setPreview] = useState(false),
    [removeBackground, setRemoveBackground] = useState(false),
    [created, setCreated] = useState<string | null>(null);
  const action = useAction(),
    current = useData<Article>(
      type === "text_change"
        ? "/nodes/" + nodeSlug + "/translations/" + initialLanguage
        : null,
      { live: false },
    ),
    node = useData<Node>(
      ["move", "new_translation", "text_change"].includes(type)
        ? "/nodes/" + nodeSlug + "?lang=" + interfaceLanguage
        : null,
      { live: false },
    );
  useEffect(() => {
    if (type !== "move" || !node.data || params.get("parent")) return;
    const crumbs = node.data.breadcrumbs || [];
    setParent(crumbs.length > 1 ? crumbs[crumbs.length - 2].id : "");
  }, [node.data]);
  useEffect(() => {
    if (current.data) {
      setTitle(current.data.title);
      setMarkdown(current.data.markdown);
    }
  }, [current.data]);
  useEffect(() => {
    return () => {
      attachments.forEach((value) => URL.revokeObjectURL(value.preview));
    };
  }, []);
  async function attach(files: FileList | null) {
    if (!files) return;
    await action.run(async () => {
      const batch = Array.from(files);
      batch.forEach(imageFormat);
      if (
        attachments.length + batch.length > 20 ||
        batch.some((file) => file.size > 20971520) ||
        [...attachments.map((value) => value.file), ...batch].reduce(
          (size, file) => size + file.size,
          0,
        ) > 104857600
      )
        throw new ApiError(400, "imageLimits");
      const values = batch.map((file) => ({
        id: crypto.randomUUID(),
        file,
        preview: URL.createObjectURL(file),
        background: false,
        inline: true,
      }));
      setAttachments([...attachments, ...values]);
      setMarkdown(
        (value) =>
          value +
          values
            .map(
              (item) =>
                "\n\n![" +
                item.file.name.replace(/[\[\]]/g, "") +
                "](" +
                publicImage(item.id, imageFormat(item.file)) +
                ")",
            )
            .join(""),
      );
    });
  }
  function publicImage(id: string, format: string) {
    return `${window.location.protocol}//${window.location.hostname}:${import.meta.env.VITE_STORAGE_PORT || 9000}/article-service/public/images/${id}.${format}`;
  }
  function imageMarkdown(item: Attachment) {
    return (
      "\n\n![" +
      item.file.name.replace(/[\[\]]/g, "") +
      "](" +
      publicImage(item.id, imageFormat(item.file)) +
      ")"
    );
  }
  function setInline(item: Attachment, enabled: boolean) {
    setAttachments((values) =>
      values.map((value) =>
        value.id === item.id ? { ...value, inline: enabled } : value,
      ),
    );
    setMarkdown((text) =>
      enabled
        ? text + imageMarkdown(item)
        : text.replace(imageMarkdown(item), ""),
    );
  }
  async function submit() {
    await action.run(async () => {
      const body: Record<string, unknown> = { type };
      if (["new_root", "new_article"].includes(type)) {
        Object.assign(body, { title, slug, language, markdown });
        if (type === "new_article") {
          if (!parent) throw new ApiError(400, "selectParent");
          body.parent_id = parent;
        }
      }
      if (type === "new_translation")
        Object.assign(body, {
          node_id: node.data?.id,
          title,
          language,
          markdown,
        });
      if (type === "text_change")
        Object.assign(body, {
          translation_id: current.data?.translation_id,
          base_version_id: current.data?.id,
          title,
          markdown,
        });
      if (type === "move")
        Object.assign(body, {
          node_id: node.data?.id,
          ...(parent ? { parent_id: parent } : {}),
        });
      if (removeBackground) body.background_changed = true;
      const proposalId =
        created || (await api<Proposal>("/proposals", "POST", body)).id;
      setCreated(proposalId);
      for (const item of attachments) {
        if (item.uploaded) continue;
        const signed = await api<{ url: string }>(
          "/proposals/" + proposalId + "/images",
          "POST",
          {
            id: item.id,
            size: item.file.size,
            format: imageFormat(item.file),
            background: item.background,
          },
        );
        await upload(signed.url, item.file);
        setAttachments((values) =>
          values.map((value) =>
            value.id === item.id ? { ...value, uploaded: true } : value,
          ),
        );
      }
      navigate("/proposal/" + proposalId, { state: { submitted: true } });
    });
  }
  if (
    (type === "text_change" && current.loading) ||
    (["move", "new_translation"].includes(type) && node.loading)
  )
    return <Loading />;
  if (current.error || node.error)
    return <ErrorMessage error={current.error || node.error} />;
  return (
    <>
      <PageHeading title="editorTitle" description="editorDescription" />
      <form className="editor-form" onSubmit={prevent(() => void submit())}>
        <fieldset className="editor-fields" disabled={!!created || action.busy}>
          <div className="editor-top panel">
            <Badge value={type} />
            {node.data && type !== "text_change" && (
              <p className="proposal-field">
                <span>{t("article")}</span>
                {node.data.title || node.data.slug}
              </p>
            )}
            {type !== "move" && (
              <div className="two-columns">
                <Field label="title">
                  <input
                    value={title}
                    onChange={(e) => {
                      setTitle(e.target.value);
                      if (!slugEdited) setSlug(slugify(e.target.value));
                    }}
                    required
                    maxLength={250}
                  />
                </Field>
                <Field label="articleLanguage">
                  <select
                    value={language}
                    onChange={(e) => setLanguage(e.target.value)}
                    disabled={type === "text_change"}
                  >
                    {["en", "ru"].map((code) => (
                      <option
                        key={code}
                        value={code}
                        disabled={
                          type === "new_translation" &&
                          !!node.data?.available_languages?.includes(code)
                        }
                      >
                        {t(code)}
                      </option>
                    ))}
                  </select>
                </Field>
              </div>
            )}
            {["new_root", "new_article"].includes(type) && (
              <Field label="slug" hint="slugHint">
                <input
                  value={slug}
                  onChange={(e) => {
                    setSlugEdited(true);
                    setSlug(e.target.value);
                  }}
                  pattern="[a-z0-9]+(-[a-z0-9]+)*"
                  required
                  maxLength={120}
                />
              </Field>
            )}
            {["new_article", "move"].includes(type) && (
              <Field label="parent">
                <NodePicker
                  value={parent}
                  onChange={setParent}
                  allowRoot={type === "move"}
                  exclude={node.data?.id}
                />
              </Field>
            )}
          </div>
          {type !== "move" && (
            <>
              <div className="editor-workspace panel">
                <div className="tabs">
                  <button
                    type="button"
                    className={!preview ? "active" : ""}
                    onClick={() => setPreview(false)}
                  >
                    <PenLine size={16} />
                    {t("write")}
                  </button>
                  <button
                    type="button"
                    className={preview ? "active" : ""}
                    onClick={() => setPreview(true)}
                  >
                    <Eye size={16} />
                    {t("preview")}
                  </button>
                  <span>{t("markdown")}</span>
                </div>
                {preview ? (
                  <div className="editor-preview">
                    <Markdown
                      text={
                        attachments.reduce(
                          (value, item) =>
                            value.replaceAll(
                              publicImage(item.id, imageFormat(item.file)),
                              item.preview,
                            ),
                          markdown,
                        ) || t("noPreview")
                      }
                      language={language}
                    />
                  </div>
                ) : (
                  <textarea
                    className="markdown-editor"
                    aria-label={t("markdown")}
                    value={markdown}
                    onChange={(e) => setMarkdown(e.target.value)}
                    required
                    spellCheck
                  />
                )}
              </div>
              <div className="panel attachment-panel">
                <div>
                  <h3>{t("images")}</h3>
                  <p>{t("uploadHint")}</p>
                </div>
                <label className="button secondary">
                  <ImagePlus size={17} />
                  {t("addImages")}
                  <input
                    className="file-input"
                    type="file"
                    aria-label={t("addImages")}
                    accept="image/png,image/jpeg,image/webp"
                    multiple
                    onChange={(e) => void attach(e.target.files)}
                  />
                </label>
                <div className="attachment-grid">
                  {attachments.map((item) => (
                    <div className="attachment" key={item.id}>
                      <img src={item.preview} alt={item.file.name} />
                      <span>{item.file.name}</span>
                      <label>
                        <input
                          type="checkbox"
                          checked={item.inline}
                          onChange={(e) => setInline(item, e.target.checked)}
                        />
                        {t("inlineImage")}
                      </label>
                      <label>
                        <input
                          type="checkbox"
                          checked={item.background}
                          onChange={(e) =>
                            setAttachments((values) =>
                              values.map((value) => ({
                                ...value,
                                background:
                                  value.id === item.id
                                    ? e.target.checked
                                    : false,
                              })),
                            )
                          }
                        />
                        {t("background")}
                      </label>
                      <button
                        type="button"
                        aria-label={t("remove")}
                        onClick={() => {
                          setAttachments((values) =>
                            values.filter((value) => value.id !== item.id),
                          );
                          setMarkdown((text) =>
                            text.replace(
                              new RegExp(
                                "!\\[[^\\]]*\\]\\(" +
                                  publicImage(
                                    item.id,
                                    imageFormat(item.file),
                                  ).replace(/[.*+?^${}()|[\]\\]/g, "\\$&") +
                                  "\\)",
                                "g",
                              ),
                              "",
                            ),
                          );
                          URL.revokeObjectURL(item.preview);
                        }}
                      >
                        <X size={15} />
                      </button>
                    </div>
                  ))}
                </div>
                {type === "text_change" && node.data?.has_own_background && (
                  <label>
                    <input
                      type="checkbox"
                      checked={removeBackground}
                      onChange={(e) => setRemoveBackground(e.target.checked)}
                    />
                    {t("removeBackground")}
                  </label>
                )}
              </div>
            </>
          )}
        </fieldset>
        <ErrorMessage error={action.error} />
        {created ? (
          <div className="notice">
            <span>{t("editorAfterUploadError")}</span>
            <button
              type="button"
              disabled={action.busy}
              onClick={() => void submit()}
            >
              {t("retryUpload")}
            </button>
            <Link to={"/proposal/" + created}>{t("proposal")}</Link>
          </div>
        ) : (
          <Submit busy={action.busy}>{t("submitProposal")}</Submit>
        )}
      </form>
    </>
  );
}
export function ProposalContent({ value }: { value: Proposal }) {
  const { t } = useI18n();
  return (
    <>
      <div className="proposal-meta">
        <Badge value={value.type} />
        <Badge value={value.status} />
        <DateText value={value.created_at} />
        <Link to={"/profile/" + value.author_id}>
          {t("author")} <UserName id={value.author_id} />
        </Link>
      </div>
      <h2>
        {value.title ||
          (value.node_slug ? (
            <NodeName slug={value.node_slug} language={value.language} />
          ) : (
            value.slug || t("proposal")
          ))}
      </h2>
      {value.node_slug && (
        <p className="proposal-field">
          <span>{t("article")}</span>
          <NodeLink slug={value.node_slug} language={value.language} />
        </p>
      )}
      {value.parent_slug && (
        <p className="proposal-field">
          <span>{t("parent")}</span>
          <NodeLink slug={value.parent_slug} language={value.language} />
        </p>
      )}
      {value.type === "move" && !value.parent_slug && (
        <p className="proposal-field">
          <span>{t("parent")}</span>
          {t("rootOption")}
        </p>
      )}
      {value.resolution_reason && (
        <div className="notice">{value.resolution_reason}</div>
      )}
      {value.background_changed && (
        <div className="notice">
          {t(
            value.background_image_id
              ? "backgroundReplacement"
              : "backgroundRemoval",
          )}
        </div>
      )}
      {value.type !== "move" && <DiffView value={value.diff} />}
      <div className="review-images">
        {value.images?.map((image) => (
          <a href={image.url} key={image.id} target="_blank" rel="noreferrer">
            <img src={image.url} alt={t("images")} />
          </a>
        ))}
      </div>
    </>
  );
}
export function ProposalPage() {
  const { id = "" } = useParams(),
    { t } = useI18n(),
    { session } = useAuth(),
    result = useData<Proposal>("/proposals/" + id),
    action = useAction();
  if (result.loading) return <Loading />;
  if (result.error) return <ErrorMessage error={result.error} />;
  const value = result.data;
  if (!value) return null;
  return (
    <>
      <PageHeading title="proposal" />
      {value.status === "pending" && (
        <div className="notice success">{t("proposalSubmitted")}</div>
      )}
      <div className="panel">
        <ProposalContent value={value} />
        {value.status === "pending" &&
          session?.user.id === value.author_id &&
          value.images.map((image) => (
            <label className="button secondary" key={image.id}>
              {t("retryUpload")}
              <input
                className="file-input"
                type="file"
                aria-label={t("retryUpload") + " " + image.id}
                accept="image/png,image/jpeg,image/webp"
                onChange={(e) => {
                  const file = e.target.files?.[0];
                  if (file)
                    void action.run(async () => {
                      const signed = await api<{ url: string }>(
                        "/proposals/" + value.id + "/images",
                        "POST",
                        {
                          id: image.id,
                          size: file.size,
                          format: imageFormat(file),
                        },
                      );
                      await upload(signed.url, file);
                      result.reload();
                      action.setSuccess("imageAttached");
                    });
                }}
              />
            </label>
          ))}
        {value.status === "pending" &&
          value.type !== "move" &&
          session?.user.id === value.author_id && (
            <label className="button secondary">
              <ImagePlus size={17} />
              {t("attachToProposal")}
              <input
                className="file-input"
                type="file"
                aria-label={t("attachToProposal")}
                accept="image/png,image/jpeg,image/webp"
                onChange={(e) => {
                  const file = e.target.files?.[0];
                  if (file)
                    void action.run(async () => {
                      const image = await api<{ url: string }>(
                        "/proposals/" + value.id + "/images",
                        "POST",
                        { size: file.size, format: imageFormat(file) },
                      );
                      await upload(image.url, file);
                      result.reload();
                      action.setSuccess("imageAttached");
                    });
                }}
              />
            </label>
          )}
        <ErrorMessage error={action.error} />
        <Success message={action.success} />
      </div>
    </>
  );
}
export function ReportForm() {
  const [params] = useSearchParams(),
    { t, language } = useI18n(),
    [reason, setReason] = useState(""),
    [done, setDone] = useState(false);
  const action = useAction(),
    type = params.get("type") || "article",
    slug = params.get("slug"),
    node = useData<Node>(slug ? "/nodes/" + slug + "?lang=" + language : null, {
      live: false,
    });
  return (
    <>
      <PageHeading
        title={type === "node_deletion" ? "requestDeletion" : "report"}
      />
      <form
        className="panel narrow"
        onSubmit={prevent(
          () =>
            void action.run(async () => {
              await api("/reports", "POST", {
                type,
                target_id: params.get("target"),
                reason,
              });
              setDone(true);
            }),
        )}
      >
        <Badge value={type} />
        {node.data && (
          <p className="proposal-field">
            <span>{t("article")}</span>
            <Link
              className="text-link"
              to={"/wiki/" + node.data.slug + "/" + language}
            >
              {node.data.title || node.data.slug}
            </Link>
          </p>
        )}
        {type === "comment" && params.get("author") && (
          <p className="proposal-field">
            <span>{t("commentAuthor")}</span>
            <UserName id={params.get("author") || ""} />
          </p>
        )}
        {type === "node_deletion" && <p>{t("deletionHint")}</p>}
        <Field label="reason">
          <textarea
            value={reason}
            onChange={(e) => setReason(e.target.value)}
            required={type === "node_deletion"}
            maxLength={4000}
            disabled={done}
          />
        </Field>
        <ErrorMessage error={action.error} />
        {done ? (
          <>
            <Success message="reportSent" />
            <Link className="button secondary" to="/reports">
              {t("myReports")}
            </Link>
          </>
        ) : (
          <Submit busy={action.busy}>{t("submitReport")}</Submit>
        )}
      </form>
    </>
  );
}
function storedLease<T extends { lease_until: string | null }>(
  key: string,
): T | null {
  try {
    const value = JSON.parse(sessionStorage.getItem(key) || "null");
    return value && parseDate(value.lease_until).getTime() > Date.now()
      ? value
      : null;
  } catch {
    return null;
  }
}
export function Moderation() {
  const { t } = useI18n(),
    { session } = useAuth(),
    [tab, setTab] = useState("proposals"),
    [proposal, setProposal] = useState<Proposal | null>(() =>
      storedLease("lore.proposal." + session?.user.id),
    ),
    [report, setReport] = useState<Report | null>(() =>
      storedLease("lore.report." + session?.user.id),
    ),
    [empty, setEmpty] = useState(false),
    [reason, setReason] = useState("");
  const action = useAction();
  useEffect(() => {
    sessionStorage.setItem(
      "lore.proposal." + session?.user.id,
      JSON.stringify(proposal),
    );
    sessionStorage.setItem(
      "lore.report." + session?.user.id,
      JSON.stringify(report),
    );
  }, [proposal, report, session?.user.id]);
  if (
    !session ||
    !["moderator", "admin", "superadmin"].includes(session.user.role)
  )
    return <ErrorMessage error={new ApiError(403, "permission_denied")} />;
  async function next() {
    await action.run(async () => {
      const value = await api<Proposal | Report | null>(
        "/moderation/" + tab + "/next",
        "POST",
        {},
      );
      setEmpty(!value);
      setReason("");
      if (tab === "proposals") setProposal(value as Proposal);
      else setReport(value as Report);
    });
  }
  async function decide(accepted: boolean) {
    await action.run(async () => {
      try {
        if (tab === "proposals" && proposal) {
          await api(
            "/moderation/proposals/" +
              proposal.id +
              "/" +
              (accepted ? "approve" : "reject"),
            "POST",
            { reason },
          );
          setProposal(null);
        }
        if (tab === "reports" && report) {
          if (
            accepted &&
            report.type === "comment" &&
            report.target_details &&
            !report.target_details.deleted
          )
            await api("/comments/" + report.target_id, "DELETE");
          await api("/moderation/reports/" + report.id + "/resolve", "POST", {
            accepted,
            reason,
          });
          setReport(null);
        }
        action.setSuccess("moderationDone");
        setEmpty(false);
      } catch (error) {
        if (
          error instanceof ApiError &&
          error.code === "active_moderation_lease_required"
        ) {
          if (tab === "proposals") setProposal(null);
          else setReport(null);
        }
        throw error;
      }
    });
  }
  const item = tab === "proposals" ? proposal : report;
  return (
    <>
      <PageHeading title="moderation" />
      <div className="tabs">
        <button
          className={tab === "proposals" ? "active" : ""}
          onClick={() => {
            setTab("proposals");
            setEmpty(false);
            action.reset();
          }}
        >
          {t("proposalQueue")}
        </button>
        <button
          className={tab === "reports" ? "active" : ""}
          onClick={() => {
            setTab("reports");
            setEmpty(false);
            action.reset();
          }}
        >
          {t("reportQueue")}
        </button>
      </div>
      <ErrorMessage error={action.error} />
      <Success message={action.success} />
      {!item && (
        <button
          className="button primary"
          disabled={action.busy}
          onClick={() => void next()}
        >
          <Plus size={17} />
          {t(tab === "proposals" ? "nextProposal" : "nextReport")}
        </button>
      )}
      {empty && <Empty text="queueEmpty" />}
      {item && (
        <div className="panel review-panel">
          <div className="lease">
            <Clock size={15} />
            {t("lease")} <DateText value={item.lease_until || ""} />
          </div>
          {tab === "proposals" && proposal ? (
            <ProposalContent value={proposal} />
          ) : (
            report && (
              <>
                <div className="row">
                  <Badge value={report.type} />
                  <Badge value={report.status} />
                </div>
                <h2>{report.reason || t("report")}</h2>
                <p>
                  <ReportTarget report={report} />
                </p>
                {report.target_details?.text && (
                  <blockquote>{report.target_details.text}</blockquote>
                )}
                {report.target_details?.deleted && <p>{t("deletedComment")}</p>}
                {report.target_details?.author_id && (
                  <Link
                    className="text-link"
                    to={"/profile/" + report.target_details.author_id}
                  >
                    {t("commentAuthor")}{" "}
                    <UserName id={report.target_details.author_id} />
                  </Link>
                )}
                {report.type === "comment" &&
                  report.target_details &&
                  !report.target_details.deleted && (
                    <p>{t("acceptCommentHint")}</p>
                  )}
                <Link
                  className="text-link"
                  to={"/profile/" + report.reporter_id}
                >
                  {t("reporter")} <UserName id={report.reporter_id} />
                </Link>
              </>
            )
          )}
          <Field label="resolutionReason">
            <textarea
              value={reason}
              onChange={(e) => setReason(e.target.value)}
              maxLength={4000}
            />
          </Field>
          <div className="row">
            <button
              className="button primary"
              disabled={action.busy}
              onClick={() => void decide(true)}
            >
              <Check size={17} />
              {t(tab === "proposals" ? "approve" : "accept")}
            </button>
            <button
              className="button danger"
              disabled={action.busy}
              onClick={() => void decide(false)}
            >
              <X size={17} />
              {t(tab === "proposals" ? "reject" : "rejectReport")}
            </button>
          </div>
        </div>
      )}
    </>
  );
}
function NodeLink({ slug, language }: { slug: string; language?: string }) {
  const { language: interfaceLanguage } = useI18n(),
    lang = language || interfaceLanguage,
    node = useData<Node>("/nodes/" + slug + "?lang=" + lang);
  return (
    <Link className="text-link" to={"/wiki/" + slug + "/" + lang}>
      {node.data?.title || slug}
    </Link>
  );
}
