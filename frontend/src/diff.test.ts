import { describe, expect, it } from "vitest";
import { wordDiff } from "./ui";
describe("wordDiff", () => {
  it("marks only the changed words of an edited line", () => {
    const result = wordDiff(
      "The harbor glows green at night.",
      "The harbor glows amber at night.",
    );
    expect(result).not.toBeNull();
    const [before, after] = result!;
    expect(
      before.filter((piece) => piece.changed).map((piece) => piece.text),
    ).toEqual(["green"]);
    expect(
      after.filter((piece) => piece.changed).map((piece) => piece.text),
    ).toEqual(["amber"]);
  });
  it("gives up on lines that share almost nothing", () => {
    expect(
      wordDiff("Completely different text here", "Nothing alike at all"),
    ).toBeNull();
  });
});
import { plainExcerpt } from "./wiki";
describe("plainExcerpt", () => {
  it("drops wiki links and table pipes from search snippets", () => {
    expect(
      plainExcerpt(
        "«HL»harbor«/HL»|Glass «HL»Harbor«/HL»]] | The capital | | Saltmere |",
      ),
    ).toBe("Glass «HL»Harbor«/HL» · The capital · Saltmere");
  });
});
import { notificationTone } from "./account";
describe("notificationTone", () => {
  const item = (type: string, data: Record<string, unknown> = {}) => ({
    id: "1",
    type,
    object_id: "2",
    read: false,
    created_at: "",
    data,
  });
  it("marks refusals red, stale edits amber and the rest green", () => {
    expect(notificationTone(item("edit_rejected"))).toBe("negative");
    expect(
      notificationTone(item("report_resolved", { status: "rejected" })),
    ).toBe("negative");
    expect(
      notificationTone(item("report_resolved", { status: "accepted" })),
    ).toBe("positive");
    expect(notificationTone(item("edit_outdated"))).toBe("warning");
    expect(notificationTone(item("edit_approved"))).toBe("positive");
  });
});
