import { afterEach, describe, expect, it, vi } from "vitest";
import { act, cleanup, render, screen } from "@testing-library/react";
import userEvent from "@testing-library/user-event";
import { I18n } from "./i18n";
import { LoadMore } from "./ui";
afterEach(cleanup);
describe("LoadMore", () => {
  it("loads the next page when the end of the list scrolls into view", async () => {
    let notify: (entries: { isIntersecting: boolean }[]) => void = () => {};
    vi.stubGlobal(
      "IntersectionObserver",
      class {
        constructor(callback: typeof notify) {
          notify = callback;
        }
        observe() {}
        disconnect() {}
      },
    );
    const onMore = vi.fn();
    const view = render(
      <I18n>
        <LoadMore onMore={onMore} count={10} />
      </I18n>,
    );
    expect(onMore).not.toHaveBeenCalled();
    await act(async () => notify([{ isIntersecting: true }]));
    expect(onMore).toHaveBeenCalledTimes(1);
    view.rerender(
      <I18n>
        <LoadMore onMore={onMore} count={10} />
      </I18n>,
    );
    expect(onMore).toHaveBeenCalledTimes(1);
    await userEvent.click(screen.getByRole("button", { name: /Load more/ }));
    expect(onMore).toHaveBeenCalledTimes(2);
    vi.unstubAllGlobals();
  });
});
