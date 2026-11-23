import { useEffect, useState } from "react";
import { Link, useLocation, useNavigate, useParams } from "react-router-dom";
import {
  ArrowRight,
  Bell,
  Check,
  Copy,
  ImagePlus,
  ShieldCheck,
  Trash2,
  UserRound,
} from "lucide-react";
import { api, getSession, imageFormat, setSession, upload } from "./api";
import { useAuth } from "./App";
import { useI18n } from "./i18n";
import {
  Badge,
  DateText,
  Empty,
  ErrorMessage,
  Field,
  Loading,
  PageHeading,
  prevent,
  Submit,
  Success,
  useAction,
  useData,
} from "./ui";
import type {
  Audit,
  Batch,
  Notification,
  Proposal,
  Report,
  Session,
  User,
} from "./types";
export function Auth({ register = false }: { register?: boolean }) {
  const { t } = useI18n(),
    navigate = useNavigate(),
    [login, setLogin] = useState(""),
    [password, setPassword] = useState("");
  const action = useAction(),
    location = useLocation();
  useEffect(() => {
    action.setSuccess("");
    setPassword("");
  }, [location.pathname]);
  return (
    <div className="auth-layout">
      <div className="auth-story">
        <div className="eyebrow">{t("brand")}</div>
        <h1>{t("homeTitle")}</h1>
        <p>{t("communityDescription")}</p>
        <div className="auth-orbit">
          <span />
          <span />
          <span />
        </div>
      </div>
      <div className="auth-form panel">
        <PageHeading
          title={register ? "register" : "loginHeading"}
          description="authDescription"
        />
        <form
          onSubmit={prevent(
            () =>
              void action.run(async () => {
                if (register)
                  await api("/auth/register", "POST", { login, password });
                const session = await api<Session>("/auth/login", "POST", {
                  login,
                  password,
                });
                setSession(session);
                navigate("/");
              }),
          )}
        >
          <Field label="loginName">
            <input
              name="login"
              autoComplete="username"
              value={login}
              onChange={(e) => setLogin(e.target.value)}
              required
              minLength={3}
              maxLength={40}
              pattern="[A-Za-z0-9_]{3,40}"
            />
          </Field>
          <Field label="password" hint={register ? "passwordHint" : undefined}>
            <input
              type="password"
              name="password"
              autoComplete={register ? "new-password" : "current-password"}
              value={password}
              onChange={(e) => setPassword(e.target.value)}
              required
              minLength={register ? 10 : 1}
              maxLength={1024}
            />
          </Field>
          <ErrorMessage error={action.error} />
          <Submit busy={action.busy}>
            {t(register ? "register" : "login")}
          </Submit>
        </form>
        <p className="auth-alternative">
          {t(register ? "haveAccount" : "needAccount")}{" "}
          <Link to={register ? "/login" : "/register"}>
            {t(register ? "login" : "register")}
            <ArrowRight size={14} />
          </Link>
        </p>
      </div>
    </div>
  );
}
export function Profile() {
  const { id } = useParams(),
    { session } = useAuth(),
    { t } = useI18n();
  const own = !id || id === session?.user.id;
  const result = useData<User>(id ? "/users/" + id : "/users/me"),
    [name, setName] = useState(""),
    [password, setPassword] = useState(""),
    [current, setCurrent] = useState("");
  const action = useAction();
  useEffect(() => {
    if (result.data) setName(result.data.login);
  }, [result.data]);
  if (result.loading) return <Loading />;
  if (result.error)
    return <ErrorMessage error={result.error} retry={result.reload} />;
  if (!result.data) return null;
  const user = result.data;
  function sync(value: User) {
    result.setData(value);
    if (own && session) setSession({ ...session, user: value });
  }
  async function avatar(file: File) {
    await action.run(async () => {
      const signed = await api<{ url: string; key: string }>(
        "/users/me/avatar",
        "POST",
        { size: file.size, format: imageFormat(file) },
      );
      await upload(signed.url, file);
      sync(await api<User>("/users/me", "PATCH", { avatar_key: signed.key }));
      action.setSuccess("saved");
    });
  }
  return (
    <>
      <PageHeading title="profile" description="profileDescription" />
      <div className="profile-panel panel">
        <div className="profile-identity">
          {user.avatar_url || user.avatar ? (
            <img
              className="avatar large"
              src={user.avatar_url || user.avatar}
              alt={t("avatar")}
            />
          ) : (
            <div className="avatar large">
              {user.login.slice(0, 1).toUpperCase()}
            </div>
          )}
          <h2>{user.login}</h2>
          <div className="row">
            <Badge value={user.role} />
            <Badge value={user.banned ? "banned" : "active"} />
          </div>
          <label className="id-label">
            {t("userId")}
            <code>{user.id}</code>
          </label>
          <button
            onClick={() =>
              void navigator.clipboard
                .writeText(user.id)
                .then(() => action.setSuccess("copied"))
            }
          >
            <Copy size={14} />
            {t("copyId")}
          </button>
          {own && (
            <label className="button secondary">
              <ImagePlus size={16} />
              {t("uploadAvatar")}
              <input
                className="file-input"
                aria-label={t("uploadAvatar")}
                type="file"
                accept="image/png,image/jpeg,image/webp"
                onChange={(e) => {
                  const file = e.target.files?.[0];
                  if (file) void avatar(file);
                }}
              />
            </label>
          )}
        </div>
        {own && (
          <form
            onSubmit={prevent(
              () =>
                void action.run(async () => {
                  const value = await api<User & { reauthenticate: boolean }>(
                    "/users/me",
                    "PATCH",
                    {
                      login: name,
                      ...(password
                        ? { password, current_password: current }
                        : {}),
                    },
                  );
                  if (value.reauthenticate) {
                    setSession(null);
                    action.setSuccess("loginAgain");
                  } else sync(value);
                  action.setSuccess(
                    value.reauthenticate ? "loginAgain" : "saved",
                  );
                  setPassword("");
                  setCurrent("");
                }),
            )}
          >
            <Field label="loginName">
              <input
                value={name}
                onChange={(e) => setName(e.target.value)}
                required
                minLength={3}
                maxLength={40}
              />
            </Field>
            <Field label="currentPassword">
              <input
                type="password"
                autoComplete="current-password"
                value={current}
                onChange={(e) => setCurrent(e.target.value)}
              />
            </Field>
            <Field label="newPassword" hint="passwordHint">
              <input
                type="password"
                autoComplete="new-password"
                value={password}
                onChange={(e) => setPassword(e.target.value)}
                minLength={10}
              />
            </Field>
            <ErrorMessage error={action.error} />
            <Success message={action.success} />
            <Submit busy={action.busy}>{t("saveProfile")}</Submit>
          </form>
        )}
      </div>
      {!own && <ErrorMessage error={action.error} />}
    </>
  );
}
function useBatch<T>(path: string) {
  const result = useData<Batch<T>>(path),
    [moreBusy, setMoreBusy] = useState(false);
  async function more() {
    if (!result.data?.next_cursor) return;
    setMoreBusy(true);
    try {
      const next = await api<Batch<T>>(
        path +
          (path.includes("?") ? "&" : "?") +
          "before=" +
          result.data.next_cursor,
      );
      result.setData({
        items: [...result.data.items, ...next.items],
        next_cursor: next.next_cursor,
      });
    } catch (error) {
      window.dispatchEvent(new CustomEvent("lore.error", { detail: error }));
    } finally {
      setMoreBusy(false);
    }
  }
  return { ...result, more, moreBusy };
}
export function MyEdits() {
  const { t } = useI18n(),
    result = useBatch<Proposal>("/users/me/edits?limit=15");
  return (
    <>
      <PageHeading title="myEdits" description="editorDescription" />
      <Link className="button primary" to="/edit?type=new_root">
        {t("createUniverse")}
      </Link>
      {result.loading ? (
        <Loading />
      ) : (
        <ErrorMessage error={result.error} retry={result.reload} />
      )}
      <div className="record-list">
        {result.data?.items.map((item) => (
          <Link
            className="record panel"
            to={"/proposal/" + item.id}
            key={item.id}
          >
            <div>
              <Badge value={item.type} />
              <h3>
                {item.title || item.node_slug || item.slug || t("proposal")}
              </h3>
              <DateText value={item.created_at} />
            </div>
            <Badge value={item.status} />
            <ArrowRight size={18} />
          </Link>
        ))}
      </div>
      {result.data && !result.data.items.length && <Empty text="emptyEdits" />}
      {result.data?.next_cursor && (
        <button disabled={result.moreBusy} onClick={() => void result.more()}>
          {t("more")}
        </button>
      )}
    </>
  );
}
export function MyReports() {
  const { t } = useI18n(),
    result = useBatch<Report>("/reports/me?limit=15");
  return (
    <>
      <PageHeading title="myReports" description="reportDescription" />
      {result.loading ? (
        <Loading />
      ) : (
        <ErrorMessage error={result.error} retry={result.reload} />
      )}
      <div className="record-list">
        {result.data?.items.map((item) => (
          <article className="record panel" key={item.id}>
            <div>
              <Badge value={item.type} />
              <h3>{item.reason || t("report")}</h3>
              <DateText value={item.created_at} />
              <p className="muted">
                {t("target")}: <code>{item.target_id}</code>
              </p>
              {item.resolution_reason && (
                <p>
                  {t("decision")}: {item.resolution_reason}
                </p>
              )}
            </div>
            <Badge value={item.status} />
          </article>
        ))}
      </div>
      {result.data && !result.data.items.length && (
        <Empty text="emptyReports" />
      )}
      {result.data?.next_cursor && (
        <button disabled={result.moreBusy} onClick={() => void result.more()}>
          {t("more")}
        </button>
      )}
    </>
  );
}
export function Notifications() {
  const { t } = useI18n(),
    result = useBatch<Notification>("/notifications?limit=30"),
    action = useAction();
  useEffect(() => {
    const receive = (event: Event) => {
      const item = (event as CustomEvent<Notification>).detail;
      result.setData((previous) => ({
        items: [
          item,
          ...(previous?.items || []).filter((value) => value.id !== item.id),
        ],
        next_cursor: previous?.next_cursor || null,
      }));
    };
    window.addEventListener("lore.notification", receive);
    return () => window.removeEventListener("lore.notification", receive);
  }, []);
  async function change(item: Notification, remove = false) {
    await action.run(async () => {
      await api(
        "/notifications/" + item.id + (remove ? "" : "/read"),
        remove ? "DELETE" : "PATCH",
        remove ? undefined : {},
      );
      result.reload();
      window.dispatchEvent(new Event("lore.notifications.changed"));
    });
  }
  return (
    <>
      <PageHeading title="notifications">
        <span className="live-pill">
          <span />
          {t("live")}
        </span>
      </PageHeading>
      <ErrorMessage error={action.error} />
      {result.loading && !result.data ? (
        <Loading />
      ) : (
        <ErrorMessage error={result.error} />
      )}
      <div className="record-list">
        {result.data?.items.map((item) => (
          <article
            className={
              "notification record panel " + (!item.read ? "unread" : "")
            }
            key={item.id}
          >
            <div className="notification-symbol">
              <Bell size={20} />
            </div>
            <div>
              <h3>{t("notification_" + item.type)}</h3>
              {typeof item.data.title === "string" && <p>{item.data.title}</p>}
              {typeof item.data.reason === "string" && item.data.reason && (
                <p>{item.data.reason}</p>
              )}
              <DateText value={item.created_at} />
              {item.type.startsWith("edit_") && (
                <Link className="text-link" to={"/proposal/" + item.object_id}>
                  {t("proposal")}
                  <ArrowRight size={14} />
                </Link>
              )}
              {item.type === "comment_reply" &&
                typeof item.data.node_slug === "string" && (
                  <Link
                    className="text-link"
                    to={
                      "/wiki/" + item.data.node_slug + "/" + item.data.language
                    }
                  >
                    {t("comment")}
                  </Link>
                )}
              {item.type === "report_resolved" && (
                <Link to="/reports">{t("myReports")}</Link>
              )}
            </div>
            <div className="row">
              {!item.read && (
                <button
                  className="icon-button"
                  title={t("markRead")}
                  aria-label={t("markRead")}
                  disabled={action.busy}
                  onClick={() => void change(item)}
                >
                  <Check size={18} />
                </button>
              )}
              <button
                className="icon-button"
                title={t("remove")}
                aria-label={t("remove")}
                disabled={action.busy}
                onClick={() => void change(item, true)}
              >
                <Trash2 size={17} />
              </button>
            </div>
          </article>
        ))}
      </div>
      {result.data && !result.data.items.length && (
        <Empty text="notificationEmpty" />
      )}
      {result.data?.next_cursor && (
        <button onClick={() => void result.more()}>{t("more")}</button>
      )}
    </>
  );
}
export function People() {
  const { t } = useI18n(),
    { session } = useAuth(),
    [id, setId] = useState(""),
    [user, setUser] = useState<User | null>(null),
    [role, setRole] = useState("user"),
    [confirm, setConfirm] = useState(false);
  const action = useAction();
  const rank = ["user", "moderator", "admin", "superadmin"].indexOf(
    session?.user.role || "user",
  );
  return (
    <>
      <PageHeading title="people" description="peopleDescription" />
      <form
        className="panel inline-form"
        onSubmit={prevent(
          () =>
            void action.run(async () => {
              const value = await api<User>("/users/" + id);
              setUser(value);
              setRole(value.role);
              setConfirm(false);
            }),
        )}
      >
        <Field label="userId">
          <input value={id} onChange={(e) => setId(e.target.value)} required />
        </Field>
        <Submit busy={action.busy}>{t("lookup")}</Submit>
      </form>
      <ErrorMessage error={action.error} />
      <Success message={action.success} />
      {user && (
        <div className="panel user-management">
          <div className="row">
            <UserRound size={30} />
            <h2>{user.login}</h2>
            <Badge value={user.role} />
            <Badge value={user.banned ? "banned" : "active"} />
          </div>
          <code>{user.id}</code>
          {["user", "moderator", "admin", "superadmin"].indexOf(user.role) >= rank ? (
            <p>{t("target_must_have_lower_role")}</p>
          ) : (
            <div className="management-actions">
              {rank >= 2 && (
                <form
                  onSubmit={prevent(
                    () =>
                      void action.run(async () => {
                        setUser(
                          await api<User>("/users/" + user.id + "/role", "PUT", {
                            role,
                          }),
                        );
                        action.setSuccess("saved");
                      }),
                  )}
                >
                  <Field label="role">
                    <select
                      value={role}
                      onChange={(e) => setRole(e.target.value)}
                    >
                      {["user", "moderator", ...(rank >= 3 ? ["admin"] : [])].map(
                        (value) => (
                          <option key={value} value={value}>
                            {t(value)}
                          </option>
                        ),
                      )}
                    </select>
                  </Field>
                  <p>{t("roleHint")}</p>
                  <Submit busy={action.busy}>{t("assignRole")}</Submit>
                </form>
              )}
              <div>
                <button
                  className="button danger"
                  onClick={() => setConfirm(true)}
                >
                  {t(user.banned ? "unban" : "ban")}
                </button>
                {confirm && (
                  <div className="notice">
                    <p>{t(user.banned ? "unbanConfirm" : "banConfirm")}</p>
                    <button
                      onClick={() =>
                        void action.run(async () => {
                          setUser(
                            await api<User>(
                              "/users/" + user.id + "/ban",
                              user.banned ? "DELETE" : "POST",
                              user.banned ? undefined : {},
                            ),
                          );
                          setConfirm(false);
                          action.setSuccess("saved");
                        })
                      }
                    >
                      {t("confirm")}
                    </button>
                    <button onClick={() => setConfirm(false)}>
                      {t("cancel")}
                    </button>
                  </div>
                )}
              </div>
            </div>
          )}
        </div>
      )}
    </>
  );
}
export function AuditPage() {
  const { t } = useI18n(),
    result = useBatch<Audit>("/audit?limit=30");
  return (
    <>
      <PageHeading title="audit" description="auditDescription" />
      {result.loading ? (
        <Loading />
      ) : (
        <ErrorMessage error={result.error} retry={result.reload} />
      )}
      <div className="table-wrap panel">
        <table>
          <thead>
            <tr>
              {["created", "author", "action", "target"].map((key) => (
                <th key={key}>{t(key)}</th>
              ))}
            </tr>
          </thead>
          <tbody>
            {result.data?.items.map((item) => (
              <tr key={item.event_id}>
                <td>
                  <DateText value={item.occurred_at} />
                </td>
                <td>
                  <Link to={"/profile/" + item.actor_id}>
                    {item.actor_id.slice(0, 8)}
                  </Link>
                </td>
                <td>
                  <span className="event-type">
                    {t("event_" + item.action.replaceAll(".", "_"))}
                  </span>
                  <details>
                    <summary>{t("details")}</summary>
                    <pre>{JSON.stringify(item.data, null, 2)}</pre>
                  </details>
                </td>
                <td>
                  <code>{item.target}</code>
                </td>
              </tr>
            ))}
          </tbody>
        </table>
        {result.data && !result.data.items.length && <Empty text="noAudit" />}
        {result.data?.next_cursor && (
          <button onClick={() => void result.more()}>{t("more")}</button>
        )}
      </div>
    </>
  );
}
