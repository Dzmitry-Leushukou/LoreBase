import { afterEach, expect, it, vi } from "vitest";
import { api, getSession, setSession, refresh } from "./api";
afterEach(() => {
  setSession(null);
  vi.unstubAllGlobals();
});
it("uses a session rotated by another tab instead of reusing its old refresh token", async () => {
  const old = {
    access_token: "old-access",
    refresh_token: "old-refresh",
    user: { id: "reader-id", login: "reader", role: "user", banned: false },
  };
  setSession(old);
  const fresh = {
    ...old,
    access_token: "new-access",
    refresh_token: "new-refresh",
  };
  localStorage.setItem("lore.session", JSON.stringify(fresh));
  const fetcher = vi.fn();
  vi.stubGlobal("fetch", fetcher);
  await refresh(old.access_token);
  expect(fetcher).not.toHaveBeenCalled();
  expect(getSession()?.refresh_token).toBe("new-refresh");
});
it("rotates once before concurrent requests and uses the fresh access token", async () => {
  const token = (expires: number) =>
    "header." + btoa(JSON.stringify({ exp: expires })) + ".signature";
  const fresh = token(Math.floor(Date.now() / 1000) + 900);
  setSession({
    access_token: token(1),
    refresh_token: "old-refresh",
    user: { id: "reader-id", login: "reader", role: "user", banned: false },
  });
  const fetcher = vi.fn(async (url: string, options: RequestInit) =>
    url === "/api/auth/refresh"
      ? new Response(
          JSON.stringify({
            access_token: fresh,
            refresh_token: "rotated-refresh",
          }),
          { status: 200 },
        )
      : new Response(
          JSON.stringify({
            authorization: (options.headers as Record<string, string>)
              .Authorization,
          }),
          { status: 200 },
        ),
  );
  vi.stubGlobal("fetch", fetcher);
  const results = await Promise.all([
    api<{ authorization: string }>("/users/me"),
    api<{ authorization: string }>("/notifications"),
  ]);
  expect(
    fetcher.mock.calls.filter(([url]) => url === "/api/auth/refresh"),
  ).toHaveLength(1);
  expect(results.map((value) => value.authorization)).toEqual([
    "Bearer " + fresh,
    "Bearer " + fresh,
  ]);
  expect(getSession()?.refresh_token).toBe("rotated-refresh");
});
