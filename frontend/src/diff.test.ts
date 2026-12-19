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
