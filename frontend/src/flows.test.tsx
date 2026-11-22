import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { cleanup, render, screen, waitFor } from "@testing-library/react";
import userEvent from "@testing-library/user-event";
import { MemoryRouter, Route, Routes } from "react-router-dom";
import { I18n } from "./i18n";
import { Auth } from "./account";
import { Home, SearchPage } from "./wiki";
import { Editor, Moderation } from "./editing";
import { api, setSession } from "./api";
vi.mock("./api", async (original) => ({
  ...(await original<typeof import("./api")>()),
  api: vi.fn(),
}));
vi.mock("./App", () => ({
  useAuth: () => ({
    session: { user: { id: "reader-id", role: "moderator", login: "reader" } },
  }),
}));
const request = vi.mocked(api);
const session = {
  access_token: "access",
  refresh_token: "refresh",
  user: { id: "reader-id", role: "user", login: "reader", banned: false },
};
function mount(element: React.ReactNode, path = "/") {
  return render(
    <MemoryRouter initialEntries={[path]}>
      <I18n>
        <Routes>
          <Route path="*" element={element} />
        </Routes>
      </I18n>
    </MemoryRouter>,
  );
}
beforeEach(() => {
  localStorage.clear();
  sessionStorage.clear();
  request.mockReset();
  setSession(null);
});
afterEach(cleanup);
describe("critical reader and review flows", () => {
  it("signs in and stores a session", async () => {
    request.mockResolvedValue(session);
    mount(<Auth />);
    await userEvent.type(screen.getByLabelText("Username"), "reader");
    await userEvent.type(screen.getByLabelText("Password"), "correct-password");
    await userEvent.click(screen.getByRole("button", { name: "Sign in" }));
    await waitFor(() =>
      expect(request).toHaveBeenCalledWith("/auth/login", "POST", {
        login: "reader",
        password: "correct-password",
      }),
    );
    expect(
      JSON.parse(localStorage.getItem("lore.session") || "null").user.login,
    ).toBe("reader");
  });
  it("browses worlds and shows safe search excerpts", async () => {
    request.mockImplementation(async (path) =>
      path.startsWith("/search")
        ? {
            items: [
              {
                slug: "geralt",
                title: "Geralt",
                language: "en",
                excerpt: "A «HL»witcher«/HL» story <script>bad</script>",
              },
            ],
          }
        : ({
            items: path.includes("/children")
              ? []
              : [
                  {
                    id: "world",
                    slug: "the-witcher",
                    title: "The Witcher",
                    path: "the_witcher",
                  },
                ],
          } as never),
    );
    const home = mount(<Home />);
    expect(
      await screen.findByRole("heading", { name: "The Witcher" }),
    ).toBeInTheDocument();
    expect(screen.getByRole("link", { name: /The Witcher/ })).toHaveAttribute(
      "href",
      "/wiki/the-witcher/en",
    );
    home.unmount();
    mount(<SearchPage />, "/search?q=witcher");
    expect(
      await screen.findByRole("heading", { name: "Geralt" }),
    ).toBeInTheDocument();
    expect(
      screen.getByText("witcher", { selector: "mark" }),
    ).toBeInTheDocument();
    expect(document.querySelector("script")).toBeNull();
  });
  it("submits a moderated universe with a generated permanent link", async () => {
    request.mockResolvedValue({ id: "proposal-id" });
    mount(<Editor />, "/edit?type=new_root");
    await userEvent.type(screen.getByLabelText("Title"), "Silver Isles");
    await userEvent.type(screen.getByLabelText("Markdown"), "A new world.");
    await userEvent.click(
      screen.getByRole("button", { name: "Submit for review" }),
    );
    await waitFor(() =>
      expect(request).toHaveBeenCalledWith("/proposals", "POST", {
        type: "new_root",
        title: "Silver Isles",
        slug: "silver-isles",
        language: "en",
        markdown: "A new world.",
      }),
    );
  });
  it("leases and approves a contribution", async () => {
    request.mockImplementation(async (path) =>
      path.endsWith("/next")
        ? {
            id: "proposal-id",
            type: "text_change",
            status: "pending",
            created_at: "2026-11-23T12:00:00Z",
            lease_until: new Date(Date.now() + 1800000)
              .toISOString()
              .replace("T", " ")
              .replace("Z", "+00"),
            author_id: "author-id",
            title: "Updated story",
            diff: [{ operation: "insert", text: "New details" }],
            images: [],
          }
        : ({ status: "approved" } as never),
    );
    const page = mount(<Moderation />);
    await userEvent.click(
      screen.getByRole("button", { name: "Review next contribution" }),
    );
    expect(await screen.findByText("New details")).toBeInTheDocument();
    page.unmount();
    mount(<Moderation />);
    expect(await screen.findByText("New details")).toBeInTheDocument();
    await userEvent.click(screen.getByRole("button", { name: "Approve" }));
    await waitFor(() =>
      expect(request).toHaveBeenCalledWith(
        "/moderation/proposals/proposal-id/approve",
        "POST",
        { reason: "" },
      ),
    );
    expect(await screen.findByText("Decision saved.")).toBeInTheDocument();
  });
});
