// A large drawing that lies in the page, so the browser scrolls it with
// everything else. (A layer fixed to the window, shifted by a script, trails
// behind the page in a fast scroll on a phone, where the page does not wait
// for scripts.)
//
// The drawing covers its whole extent when that is small enough, as on
// phones: then nothing ever moves it but the page. On large screens it
// covers the window and some more, and is moved along in the page, and drawn
// again in the same frame, only when the window nears its edge.

const MOST_PIXELS = 9_000_000;
const SPARE = 0.6; // window heights more than the window, when not whole
const MARGIN = 0.1; // window heights kept between the window and the layer's edge

// Lengths are in px, from the top of `anchor`, the section it belongs to
// (position: relative; the layer is position: absolute; top: 0 in it).
export function createPageLayer(anchor: HTMLElement, layer: HTMLElement) {
  let extent = { top: 0, bottom: 0 };
  let top = 0;
  let height = 0;
  const place = (next: number) => {
    top = Math.round(next);
    layer.style.transform = `translate(-50%, ${top}px)`;
  };
  return {
    get top() { return top; },
    get height() { return height; },
    size(nextExtent: { top: number; bottom: number }, width: number, ratio: number) {
      extent = nextExtent;
      const whole = Math.ceil(extent.bottom - extent.top);
      height = whole * width * ratio * ratio <= MOST_PIXELS
        ? whole
        : Math.min(whole, Math.ceil(window.innerHeight * (1 + SPARE)));
      layer.style.height = `${height}px`;
      place(extent.top);
      this.follow();
    },
    // Keeps the window covered. True when the layer moved: draw it again now.
    follow() {
      if (height >= extent.bottom - extent.top) return false;
      const windowTop = -anchor.getBoundingClientRect().top;
      const windowHeight = window.innerHeight;
      const margin = windowHeight * MARGIN;
      if (windowTop - margin >= top && windowTop + windowHeight + margin <= top + height) return false;
      const next = Math.round(Math.max(extent.top, Math.min(extent.bottom - height, windowTop - (height - windowHeight) / 2)));
      if (next === top) return false;
      place(next);
      return true;
    },
  };
}
