// Where the page is scrolled to, from one place: everything that follows
// the scroll reads it here and is told here when it moves.
//
// A page scrolled by the browser reads the window's scroll and its scroll
// event. A page in a scroll view (PageScrollView.svelte) is moved by script:
// it hands over where the content is drawn, in the very step that draws it
// there, and the listeners run in that step. What they place then lands in
// the same frame as the text, never one behind.

import type { Attachment } from "svelte/attachments";

type Listener = () => void;

// A scroll view the page is in.
export type PageScrollSource = {
  height: () => number; // the whole page's
  root: () => Element | null; // the box the page is seen through
  bleed?: () => number; // how far that box reaches past the window's top and bottom
  scrollTo: (top: number, behavior?: ScrollBehavior) => void;
};

let source: PageScrollSource | undefined;
let drawn = 0; // where the scroll view draws the page
const listeners = new Set<Listener>();
let onWindow = false;

function tell() {
  for (const listener of listeners) listener();
}

// The window's scroll event is listened to only while the browser scrolls
// the page and something follows it.
function follow() {
  if (typeof window === "undefined") return;
  const wanted = !source && listeners.size > 0;
  if (wanted === onWindow) return;
  onWindow = wanted;
  if (wanted) window.addEventListener("scroll", tell, { passive: true });
  else window.removeEventListener("scroll", tell);
}

export const pageScroll = {
  // How far the page is scrolled, in px. In a scroll view this is where the
  // content is drawn: below 0 or past the end while it gives at an end.
  get y() {
    if (source) return drawn;
    return typeof window === "undefined" ? 0 : window.scrollY;
  },
  // The whole page's height.
  get height() {
    if (source) return source.height();
    return typeof document === "undefined" ? 0 : document.documentElement.scrollHeight;
  },
  // Runs the listener whenever the page moves, in the step that moves it.
  subscribe(listener: Listener) {
    listeners.add(listener);
    follow();
    return () => {
      listeners.delete(listener);
      follow();
    };
  },
  scrollTo(top: number, behavior: ScrollBehavior = "auto") {
    if (source) source.scrollTo(top, behavior);
    else if (typeof window !== "undefined") window.scrollTo({ top, behavior });
  },
  // A scroll view takes the page over; the returned function gives it back.
  attach(next: PageScrollSource) {
    source = next;
    drawn = 0;
    follow();
    return () => {
      if (source !== next) return;
      source = undefined;
      drawn = 0;
      follow();
    };
  },
  // The root for an IntersectionObserver with a rootMargin: a scroll view
  // clips its content, and a margin only reaches past a clip that is the
  // observer's own root. Null, the window, while the browser scrolls.
  get root() {
    return source?.root() ?? null;
  },
  // How far the scroll view reaches past the window's top and bottom, in px:
  // on a phone the page is drawn there too, under the browser's bars. What is
  // placed from the view's top (a pin, what is fixed) is this much lower.
  get bleed() {
    return source?.bleed?.() ?? 0;
  },
  // True while a scroll view moves the page, false while the browser does.
  get inView() {
    return source !== undefined;
  },
  // The scroll view's step: the page is drawn at `y` now.
  place(y: number) {
    if (y === drawn) return;
    drawn = y;
    tell();
  },
};

// For an element with position: fixed. In a scroll view the content is moved
// by a transform, and what is fixed inside it is fixed to the content, not
// to the window: this moves it back by as much as the content is moved, in
// the same step, so it stays where it is in the window.
export const fixedInWindow: Attachment<HTMLElement> = (element) => {
  const hold = () => {
    const down = source ? drawn + pageScroll.bleed : 0;
    const translate = down ? `0 ${down}px` : "";
    if (element.style.translate !== translate) element.style.translate = translate;
  };
  hold();
  const release = pageScroll.subscribe(hold);
  return () => {
    release();
    element.style.translate = "";
  };
};
