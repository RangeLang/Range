const shellSelector = "range-site-shell";
const routeCache = new Map();
let navigationInFlight = false;

function routeKey(destination) {
  const url = new URL(destination, location.href);
  return `${url.pathname}${url.search}`;
}

function fetchRoute(destination) {
  const key = routeKey(destination);
  if (!routeCache.has(key)) {
    routeCache.set(key, fetch(destination, {
      headers: { accept: "text/html" },
    }).then(async (response) => {
      if (!response.ok) throw new Error(`Navigation failed with ${response.status}`);
      return new DOMParser().parseFromString(await response.text(), "text/html");
    }).catch((error) => {
      routeCache.delete(key);
      throw error;
    }));
  }
  return routeCache.get(key);
}

function anchorFromEvent(event) {
  return event.composedPath().find((node) => node instanceof HTMLAnchorElement);
}

function canHandle(anchor) {
  return Boolean(anchor && !anchor.target && !anchor.download && anchor.origin === location.origin);
}

function warmRoute(anchor) {
  if (!canHandle(anchor)) return;
  const destination = new URL(anchor.href);
  if (!destination.hash && destination.href !== location.href) fetchRoute(destination.href).catch(() => {});
}

async function loadRoute(destination, historyMode) {
  if (navigationInFlight) return;
  navigationInFlight = true;

  try {
    const nextDocument = await fetchRoute(destination);
    const currentShell = document.querySelector(shellSelector);
    const nextShell = nextDocument.querySelector(shellSelector);
    if (!currentShell || !nextShell) throw new Error("Range shell missing");

    currentShell.replaceChildren(...nextShell.cloneNode(true).childNodes);
    document.title = nextDocument.title;
    if (historyMode === "push") history.pushState({}, "", destination);
    scrollTo({ top: 0, left: 0, behavior: "instant" });
  } catch {
    location.assign(destination);
  } finally {
    navigationInFlight = false;
  }
}

document.addEventListener("pointerover", (event) => warmRoute(anchorFromEvent(event)), { passive: true });
document.addEventListener("focusin", (event) => warmRoute(anchorFromEvent(event)));

document.addEventListener("click", (event) => {
  if (event.defaultPrevented || event.button !== 0 || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey) return;
  const anchor = anchorFromEvent(event);
  if (!canHandle(anchor)) return;
  const destination = new URL(anchor.href);
  if (destination.hash || destination.href === location.href) return;

  event.preventDefault();
  loadRoute(destination.href, "push");
});

// Back and forward are SvelteKit's: swapping the HTML here too left a page with nothing running.

const likelyNextRoute = location.pathname === "/" ? "/introduction" : "/";
const warmLikelyRoute = () => fetchRoute(likelyNextRoute).catch(() => {});
if ("requestIdleCallback" in window) requestIdleCallback(warmLikelyRoute, { timeout: 1200 });
else setTimeout(warmLikelyRoute, 250);
