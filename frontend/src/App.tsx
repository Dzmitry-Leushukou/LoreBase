import { createContext, useContext, useEffect, useState } from "react";
import {
  Link,
  NavLink,
  Route,
  Routes,
  useLocation,
  useNavigate,
} from "react-router-dom";
import {
  Bell,
  BookOpen,
  Compass,
  FilePenLine,
  Flag,
  LogOut,
  Menu,
  Search,
  ShieldCheck,
  Users,
  ScrollText,
  UserRound,
  X,
  Plus,
} from "lucide-react";
import { api, getSession, setSession, streamNotifications } from "./api";
import { useI18n } from "./i18n";
import { ErrorMessage, useData } from "./ui";
import type { Batch, Notification, Session } from "./types";
import { Home, Wiki, History, SearchPage } from "./wiki";
import {
  Auth,
  Profile,
  MyEdits,
  MyReports,
  Notifications,
  People,
  AuditPage,
} from "./account";
import { Editor, ProposalPage, Moderation, ReportForm } from "./editing";
const AuthContext = createContext<{ session: Session | null }>({
  session: null,
});
export const useAuth = () => useContext(AuthContext);
export function RequireAuth({ children }: { children: React.ReactNode }) {
  const { session } = useAuth(),
    { t } = useI18n();
  return session ? (
    <>{children}</>
  ) : (
    <div className="empty">
      <p>{t("signInRequired")}</p>
      <Link className="button primary" to="/login">
        {t("login")}
      </Link>
    </div>
  );
}
export function App() {
  const [session, setCurrent] = useState(getSession),
    [menu, setMenu] = useState(false),
    [error, setError] = useState<unknown>(null);
  const { t, language, setLanguage } = useI18n();
  const location = useLocation(),
    navigate = useNavigate();
  const notices = useData<Batch<Notification>>(
    session ? "/notifications?limit=100" : null,
  );
  useEffect(() => {
    window.addEventListener("lore.notifications.changed", notices.reload);
    return () =>
      window.removeEventListener("lore.notifications.changed", notices.reload);
  }, []);
  useEffect(() => {
    const listener = () => setCurrent(getSession());
    const fail = (event: Event) => setError((event as CustomEvent).detail);
    window.addEventListener("lore.session", listener);
    window.addEventListener("lore.error", fail);
    return () => {
      window.removeEventListener("lore.session", listener);
      window.removeEventListener("lore.error", fail);
    };
  }, []);
  useEffect(() => {
    if (!session) return;
    const controller = new AbortController();
    void streamNotifications((item) => {
      notices.setData((previous) => ({
        items: [
          item,
          ...(previous?.items || []).filter((value) => value.id !== item.id),
        ],
        next_cursor: previous?.next_cursor || null,
      }));
      window.dispatchEvent(
        new CustomEvent("lore.notification", { detail: item }),
      );
    }, controller.signal);
    return () => controller.abort();
  }, [session?.user.id]);
  useEffect(() => {
    setMenu(false);
    window.scrollTo(0, 0);
  }, [location.pathname]);
  async function logout() {
    try {
      await api("/auth/logout", "POST", {
        refresh_token: session?.refresh_token,
      });
    } finally {
      setSession(null);
      navigate("/");
    }
  }
  const moderator =
    !!session &&
    ["moderator", "admin", "superadmin"].includes(session.user.role);
  const unread = notices.data?.items.filter((value) => !value.read).length || 0;
  const nav = [
    { to: "/", label: "universes", icon: Compass },
    { to: "/search", label: "search", icon: Search },
    ...(session
      ? [
          { to: "/edits", label: "myEdits", icon: FilePenLine },
          { to: "/reports", label: "myReports", icon: Flag },
          { to: "/notifications", label: "notifications", icon: Bell },
        ]
      : []),
    ...(moderator
      ? [
          { to: "/moderation", label: "moderation", icon: ShieldCheck },
          { to: "/people", label: "people", icon: Users },
        ]
      : []),
    ...(session ? [{ to: "/audit", label: "audit", icon: ScrollText }] : []),
  ];
  return (
    <AuthContext.Provider value={{ session }}>
      <div className="app">
        <header className="header">
          <button
            className="icon-button mobile-toggle"
            aria-label={t("navigation")}
            onClick={() => setMenu(!menu)}
          >
            {menu ? <X size={21} /> : <Menu size={21} />}
          </button>
          <Link className="brand" to="/">
            <img src="/mark.svg" alt="" />
            <span>
              {t("brand")}
              <small>{t("tagline")}</small>
            </span>
          </Link>
          <form className="header-search" onSubmit={preventSearch}>
            <Search size={18} />
            <input
              name="q"
              aria-label={t("search")}
              placeholder={t("searchPlaceholder")}
              defaultValue=""
            />
            <kbd>⌕</kbd>
          </form>
          <div className="header-actions">
            <select
              className="language-switch"
              aria-label={t("interfaceLanguage")}
              value={language}
              onChange={(e) => setLanguage(e.target.value)}
            >
              <option value="en">{t("enShort")}</option>
              <option value="ru">{t("ruShort")}</option>
            </select>
            {session ? (
              <>
                <Link
                  className="notification-bell icon-button"
                  aria-label={t("notifications")}
                  to="/notifications"
                >
                  <Bell size={21} />
                  {unread > 0 && <span className="unread-dot" />}
                </Link>
                <Link className="user-chip" to="/account">
                  {session.user.avatar_url ? (
                    <img
                      className="avatar small"
                      src={session.user.avatar_url}
                      alt=""
                    />
                  ) : (
                    <span className="avatar small">
                      {session.user.login.slice(0, 1).toUpperCase()}
                    </span>
                  )}
                  <span>{session.user.login}</span>
                </Link>
              </>
            ) : (
              <>
                <Link className="text-link" to="/login">
                  {t("login")}
                </Link>
                <Link className="button primary compact" to="/register">
                  {t("register")}
                </Link>
              </>
            )}
          </div>
        </header>
        <aside className={"sidebar " + (menu ? "open" : "")}>
          <div className="eyebrow">{t("explore")}</div>
          <nav>
            {nav.map(({ to, label, icon: Icon }) => (
              <NavLink to={to} end={to === "/"} key={to}>
                <Icon size={19} />
                {t(label)}
              </NavLink>
            ))}
          </nav>
          <Link className="sidebar-create" to="/edit?type=new_root">
            <Plus size={19} />
            {t("createUniverse")}
          </Link>
          <div className="sidebar-bottom">
            <BookOpen size={23} />
            <p>{t("footer")}</p>
            {session && (
              <button onClick={logout}>
                <LogOut size={16} />
                {t("logout")}
              </button>
            )}
          </div>
        </aside>
        <main className="main">
          <ErrorMessage error={error} />
          {!!error && (
            <button onClick={() => setError(null)}>{t("close")}</button>
          )}
          <Routes>
            <Route path="/" element={<Home />} />
            <Route path="/wiki/:slug/:lang?" element={<Wiki />} />
            <Route path="/history/:slug/:lang" element={<History />} />
            <Route path="/search" element={<SearchPage />} />
            <Route path="/login" element={<Auth />} />
            <Route path="/register" element={<Auth register />} />
            <Route
              path="/account"
              element={
                <RequireAuth>
                  <Profile />
                </RequireAuth>
              }
            />
            <Route path="/profile/:id" element={<Profile />} />
            <Route
              path="/edits"
              element={
                <RequireAuth>
                  <MyEdits />
                </RequireAuth>
              }
            />
            <Route
              path="/reports"
              element={
                <RequireAuth>
                  <MyReports />
                </RequireAuth>
              }
            />
            <Route
              path="/notifications"
              element={
                <RequireAuth>
                  <Notifications />
                </RequireAuth>
              }
            />
            <Route
              path="/edit"
              element={
                <RequireAuth>
                  <Editor key={location.search} />
                </RequireAuth>
              }
            />
            <Route
              path="/proposal/:id"
              element={
                <RequireAuth>
                  <ProposalPage />
                </RequireAuth>
              }
            />
            <Route
              path="/report"
              element={
                <RequireAuth>
                  <ReportForm />
                </RequireAuth>
              }
            />
            <Route
              path="/moderation"
              element={
                <RequireAuth>
                  <Moderation />
                </RequireAuth>
              }
            />
            <Route
              path="/people"
              element={
                <RequireAuth>
                  <People />
                </RequireAuth>
              }
            />
            <Route
              path="/audit"
              element={
                <RequireAuth>
                  <AuditPage />
                </RequireAuth>
              }
            />
            <Route
              path="*"
              element={<div className="empty">{t("notFound")}</div>}
            />
          </Routes>
          <footer>
            {t("brand")}
            <span>{t("footer")}</span>
          </footer>
        </main>
      </div>
    </AuthContext.Provider>
  );
  function preventSearch(event: React.FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const query = new FormData(event.currentTarget).get("q");
    navigate("/search?q=" + encodeURIComponent(String(query || "")));
  }
}
