import type { Session } from "./types";
let session: Session | null = readSession();
let refreshFlight: Promise<void> | null = null;
function readSession(): Session | null {
  try {
    return JSON.parse(localStorage.getItem("lore.session") || "null");
  } catch {
    return null;
  }
}
export function getSession() {
  return session;
}
export function setSession(value: Session | null) {
  session = value;
  if (value) localStorage.setItem("lore.session", JSON.stringify(value));
  else localStorage.removeItem("lore.session");
  window.dispatchEvent(new Event("lore.session"));
}
window.addEventListener("storage", (event) => {
  if (event.key === "lore.session") {
    session = readSession();
    window.dispatchEvent(new Event("lore.session"));
  }
});
export class ApiError extends Error {
  constructor(
    public status: number,
    public code: string,
    public details: Record<string, unknown> = {},
  ) {
    super(code);
  }
}
async function decode(response: Response) {
  const raw = await response.text();
  let body;
  try {
    body = raw ? JSON.parse(raw) : null;
  } catch {
    throw new ApiError(response.status, "service_unavailable");
  }
  if (!response.ok)
    throw new ApiError(
      response.status,
      body?.error || "service_unavailable",
      body,
    );
  return body;
}
export async function refresh(expectedAccess = session?.access_token) {
  if (!refreshFlight) {
    const rotate = async () => {
      const stored = readSession();
      if (stored?.access_token !== expectedAccess) {
        setSession(stored);
        if (!stored) throw new ApiError(401, "authentication_required");
        return;
      }
      const current = session;
      if (!current) throw new ApiError(401, "authentication_required");
      try {
        const result = await decode(
          await fetch("/api/auth/refresh", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ refresh_token: current.refresh_token }),
          }),
        );
        if (session === current)
          setSession({
            ...current,
            ...result,
            user: result.user || current.user,
          });
      } catch (error) {
        if (error instanceof ApiError && [401, 403].includes(error.status))
          setSession(null);
        throw error;
      }
    };
    refreshFlight = (async () => {
      if (navigator.locks)
        await navigator.locks.request("lore.refresh", rotate);
      else await rotate();
    })().finally(() => {
      refreshFlight = null;
    });
  }
  return refreshFlight;
}
function expiring() {
  try {
    return (
      JSON.parse(
        atob(
          session!.access_token
            .split(".")[1]
            .replace(/-/g, "+")
            .replace(/_/g, "/"),
        ),
      ).exp *
        1000 <
      Date.now() + 30000
    );
  } catch {
    return true;
  }
}
export async function api<T = unknown>(
  path: string,
  method = "GET",
  body?: unknown,
  retry = true,
): Promise<T> {
  if (session && expiring()) await refresh();
  const requestAccess = session?.access_token;
  const response = await fetch("/api" + path, {
    method,
    headers: {
      ...(body !== undefined ? { "Content-Type": "application/json" } : {}),
      ...(session ? { Authorization: "Bearer " + session.access_token } : {}),
    },
    ...(body !== undefined ? { body: JSON.stringify(body) } : {}),
  });
  if (response.status === 401 && session && retry) {
    await refresh(requestAccess);
    return api<T>(path, method, body, false);
  }
  try {
    const value = (await decode(response)) as T;
    if (method !== "GET")
      window.setTimeout(() =>
        window.dispatchEvent(new CustomEvent("lore.refresh")),
      );
    return value;
  } catch (error) {
    if (error instanceof ApiError && error.code === "user_banned" && session) {
      setSession(null);
      window.dispatchEvent(new CustomEvent("lore.error", { detail: error }));
    }
    throw error;
  }
}
export async function upload(url: string, file: File) {
  const response = await fetch(url, {
    method: "PUT",
    headers: { "Content-Type": file.type },
    body: file,
  });
  if (!response.ok) throw new ApiError(response.status, "upload_failed");
}
export function imageFormat(file: File) {
  const format = file.type.replace("image/", "");
  if (!["png", "jpeg", "webp"].includes(format))
    throw new ApiError(400, "unsupported_image_format");
  return format;
}
export async function streamNotifications(
  onValue: (value: import("./types").Notification) => void,
  signal: AbortSignal,
) {
  let after = "";
  while (!signal.aborted && session) {
    try {
      if (expiring()) await refresh();
      const response = await fetch("/api/notifications/stream", {
        headers: {
          Authorization: "Bearer " + session!.access_token,
          ...(after ? { "Last-Event-ID": after } : {}),
        },
        signal,
      });
      if (response.status === 401) {
        await refresh();
        continue;
      }
      if (response.status === 403) {
        await api("/notifications");
        return;
      }
      if (!response.ok || !response.body)
        throw new ApiError(response.status, "service_unavailable");
      const reader = response.body.getReader(),
        decoder = new TextDecoder();
      let buffer = "";
      while (!signal.aborted) {
        const { value, done } = await reader.read();
        if (done) break;
        buffer += decoder
          .decode(value, { stream: true })
          .replace(/\r\n/g, "\n");
        let split;
        while ((split = buffer.indexOf("\n\n")) !== -1) {
          const frame = buffer.slice(0, split);
          buffer = buffer.slice(split + 2);
          const data = frame
            .split("\n")
            .filter((line) => line.startsWith("data: "))
            .map((line) => line.slice(6))
            .join("\n");
          if (data) {
            const item = JSON.parse(data);
            after = item.id;
            onValue(item);
          }
        }
      }
    } catch (error) {
      if (signal.aborted) return;
      if (error instanceof ApiError && error.status === 403) return;
    }
    await new Promise<void>((resolve) => {
      const timer = setTimeout(resolve, 1500);
      signal.addEventListener(
        "abort",
        () => {
          clearTimeout(timer);
          resolve();
        },
        { once: true },
      );
    });
  }
}
