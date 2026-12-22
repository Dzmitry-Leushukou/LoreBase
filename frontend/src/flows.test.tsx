import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { cleanup, render, screen, waitFor } from "@testing-library/react";
import userEvent from "@testing-library/user-event";
import { MemoryRouter, Route, Routes } from "react-router-dom";
import { I18n } from "./i18n";
import { Auth } from "./account";
import { History, Home, SearchPage } from "./wiki";
import { Editor, Moderation } from "./editing";
import { api, setSession, ApiError, upload } from "./api";
import { Discussion } from "./discussion";
vi.mock("./api", async (original) => ({
  ...(await original<typeof import("./api")>()),
  api: vi.fn(),
  upload: vi.fn(),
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
  vi.mocked(upload).mockReset();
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
  it("keeps the second comment batch visible after a reply", async () => {
    const comments = Array.from({ length: 6 }, (_, index) => ({
      id: String(index),
      translation_id: "translation",
      author_id: "other",
      text: "Observation " + index,
      has_replies: false,
      created_at: "2026-11-23T12:00:00Z",
    }));
    request.mockImplementation(async (path, method) => {
      if (method === "POST") return {} as never;
      if (path.startsWith("/comments/5/"))
        return {
          items: [
            { ...comments[0], id: "reply", text: "Reply on second batch" },
          ],
          next_cursor: null,
        } as never;
      return {
        items: comments.slice(
          path.includes("after=2") ? 3 : 0,
          path.includes("after=2") ? 6 : 3,
        ),
        next_cursor: path.includes("after=2") ? null : "2",
      } as never;
    });
    mount(<Discussion translation="translation" />);
    await userEvent.click(
      await screen.findByRole("button", { name: "Load more" }),
    );
    const item = screen.getByText("Observation 5").closest("article")!;
    await userEvent.click(item.querySelector("button")!);
    await userEvent.type(
      screen.getByLabelText("Reply"),
      "Reply on second batch",
    );
    await userEvent.click(screen.getByRole("button", { name: "Post reply" }));
    expect(
      await screen.findByText("Reply on second batch"),
    ).toBeInTheDocument();
    expect(screen.getByText("Observation 5")).toBeInTheDocument();
    expect(screen.getByText("Observation 0")).toBeInTheDocument();
  });
  function mountHistory(count: number) {
    const versions = Array.from({ length: count }, (_, index) => ({
      id: "version" + index,
      title: "Geralt",
      author_id: "other",
      created_at: "2026-11-23T12:00:00Z",
    }));
    request.mockImplementation(async (path) => {
      if (path.endsWith("/history"))
        return { items: versions, next_cursor: null } as never;
      if (path.startsWith("/diff")) return { lines: [], diff: [] } as never;
      return { id: "other", login: "other" } as never;
    });
    mount(<History />);
  }
  it("compares the only two versions without asking to pick them", async () => {
    mountHistory(2);
    await waitFor(() =>
      expect(request).toHaveBeenCalledWith("/diff?from=version1&to=version0"),
    );
    expect(screen.queryByRole("radio")).toBeNull();
  });
  it("shows no comparison for a single version", async () => {
    mountHistory(1);
    await screen.findByRole("heading", { name: "Geralt" });
    expect(screen.queryByRole("radio")).toBeNull();
    expect(screen.queryByText("Older version")).toBeNull();
  });
  it.each([
    ["endpoint_not_found", "Страница не найдена. Проверьте адрес."],
    ["unknown_code", "Что-то пошло не так. Попробуйте снова."],
  ])("explains %s in the interface language", async (code, message) => {
    localStorage.setItem("lore.language", "ru");
    request.mockRejectedValue(new ApiError(404, code));
    const { container } = mount(<History />);
    expect(await screen.findByRole("alert")).toHaveTextContent(message);
    expect(container.querySelector(".panel")).toBeNull();
  });
  it("never compares a version with itself", async () => {
    mountHistory(3);
    const radio = async (side: string, index: number) =>
      (await screen.findAllByRole("radio", { name: new RegExp("^" + side) }))[
        index
      ];
    await userEvent.click(await radio("Later", 1));
    expect(await radio("Earlier", 2)).toBeChecked();
    await waitFor(() =>
      expect(request).toHaveBeenLastCalledWith(
        "/diff?from=version2&to=version1",
      ),
    );
    await userEvent.click(await radio("Earlier", 1));
    expect(await radio("Later", 0)).toBeChecked();
    await waitFor(() =>
      expect(request).toHaveBeenLastCalledWith(
        "/diff?from=version1&to=version0",
      ),
    );
  });
  it("switches versions while the previous comparison is still loading", async () => {
    mountHistory(3);
    const respond = request.getMockImplementation()!;
    request.mockImplementation((path, ...rest) =>
      path === "/diff?from=version1&to=version0"
        ? new Promise<never>(() => {})
        : respond(path, ...rest),
    );
    const radios = await screen.findAllByRole("radio", { name: /^Earlier/ });
    await userEvent.click(radios[2]);
    await waitFor(() =>
      expect(request).toHaveBeenCalledWith("/diff?from=version2&to=version0"),
    );
    expect(await screen.findByText("No text changes.")).toBeInTheDocument();
  });
  it("uploads a background without changing text and retries the same proposal and image", async () => {
    vi.spyOn(URL, "createObjectURL").mockReturnValue("blob:preview");
    vi.spyOn(URL, "revokeObjectURL").mockImplementation(() => {});
    request.mockImplementation(async (path) =>
      path.endsWith("/images")
        ? { url: "https://storage.test/upload" }
        : ({ id: "proposal-id" } as never),
    );
    vi.mocked(upload)
      .mockRejectedValueOnce(new ApiError(503, "upload_failed"))
      .mockResolvedValue(undefined);
    mount(<Editor />, "/edit?type=new_root");
    await userEvent.type(screen.getByLabelText("Title"), "Background world");
    await userEvent.type(screen.getByLabelText("Markdown"), "Original text");
    await userEvent.upload(
      screen.getByLabelText("Attach images"),
      new File(["png"], "forest.png", { type: "image/png" }),
    );
    await userEvent.click(screen.getByLabelText("Include in article text"));
    await userEvent.click(screen.getByLabelText("Use as background"));
    await userEvent.click(
      screen.getByRole("button", { name: "Submit for review" }),
    );
    await userEvent.click(
      await screen.findByRole("button", { name: "Retry image upload" }),
    );
    await waitFor(() => expect(upload).toHaveBeenCalledTimes(2));
    const proposals = request.mock.calls.filter(
      ([path]) => path === "/proposals",
    );
    expect(proposals).toHaveLength(1);
    expect(proposals[0][2]).toMatchObject({ markdown: "Original text" });
    const images = request.mock.calls.filter(([path]) =>
      path.endsWith("/images"),
    );
    expect(images).toHaveLength(2);
    expect(images[0][2]).toEqual(images[1][2]);
    expect(images[0][2]).toMatchObject({ background: true });
  });
  it("offers the next item when another reviewer invalidates a lease", async () => {
    request.mockImplementation(async (path) => {
      if (path.endsWith("/approve"))
        throw new ApiError(409, "active_moderation_lease_required");
      return {
        id: "stale",
        title: "Leased contribution",
        type: "text_change",
        status: "pending",
        author_id: "other",
        created_at: "2026-11-23T12:00:00Z",
        lease_until: new Date(Date.now() + 1800000).toISOString(),
        diff: [],
        images: [],
      } as never;
    });
    mount(<Moderation />);
    await userEvent.click(
      screen.getByRole("button", { name: "Review next contribution" }),
    );
    await userEvent.click(
      await screen.findByRole("button", { name: "Approve" }),
    );
    expect(
      await screen.findByRole("button", { name: "Review next contribution" }),
    ).toBeEnabled();
    expect(screen.getByRole("alert")).toHaveTextContent(
      "This reservation has expired",
    );
  });
});
