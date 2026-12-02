// Local-only performance telemetry for the site. The local preview server
// (RANGE_LOCAL_PREVIEW=1) puts this script first in <head> and serves it at
// /__perf/agent.js; production pages never load it. It measures the page in
// the reader's own browser and posts one record a second to /__perf, which
// the local server appends to Website/.local-perf/samples.jsonl.
//
// It also holds the kill switches: ?no=audio,whirlpool,... turns a subsystem
// off (its tagged loops parked, its layers hidden, audio suspended, reverb
// emptied), and ?bisect=1 cycles through them by itself once the song plays.
// Components tag their loops through $lib/local-perf (frame, timed, perfOff).
(() => {
  if (window.__rangePerf) return;

  const GROUPS = ["audio", "sky", "whirlpool", "processor", "file", "figures", "code", "overlay", "reverb", "cloud", "layer"];
  const params = new URLSearchParams(location.search);
  const off = new Set((params.get("no") || "").split(",").map((name) => name.trim()).filter(Boolean));
  const realRaf = window.requestAnimationFrame.bind(window);
  const realCancel = window.cancelAnimationFrame.bind(window);
  const realSetTimeout = window.setTimeout.bind(window);
  const realSetInterval = window.setInterval.bind(window);
  const now = () => performance.now();
  const listeners = new Set();

  // ---- where a call came from ------------------------------------------
  function site() {
    const limit = Error.stackTraceLimit;
    Error.stackTraceLimit = 6;
    const stack = new Error().stack || "";
    Error.stackTraceLimit = limit;
    for (const line of stack.split("\n").slice(1)) {
      if (line.includes("/__perf/agent.js") || line.includes("local-perf")) continue;
      const match = line.match(/(?:\(|at )([^\s()]+:\d+:\d+)\)?\s*$/);
      if (match) return match[1].replace(location.origin, "");
    }
    return "unknown";
  }

  // ---- time spent, per loop or handler, this second ----------------------
  let spent = new Map();
  function add(name, ms, flush) {
    let entry = spent.get(name);
    if (!entry) spent.set(name, (entry = { ms: 0, flushMs: 0, calls: 0 }));
    if (flush) entry.flushMs += ms;
    else {
      entry.ms += ms;
      entry.calls += 1;
    }
  }
  function timedCall(name, callback, self, args) {
    const start = now();
    try {
      return callback.apply(self, args);
    } finally {
      const end = now();
      add(name, end - start, false);
      // Svelte flushes its effects in a microtask queued during the call:
      // this one runs after it, so the gap is the flush the call caused.
      queueMicrotask(() => add(name, now() - end, true));
    }
  }

  // ---- kill switches -----------------------------------------------------
  // A tag is "group+group/part"; it is parked when it is on a layer and
  // "layer" is off, or when every one of its other groups is off.
  function parked(name) {
    const groups = name.split("/")[0].split("+");
    if (groups.includes("layer") && off.has("layer")) return true;
    const own = groups.filter((group) => group !== "layer" && GROUPS.includes(group));
    return own.length > 0 && own.every((group) => off.has(group));
  }

  // ---- animation frames ---------------------------------------------------
  let nextId = 1;
  const frames = new Map();
  function schedule(name, callback) {
    const id = nextId++;
    const entry = { name, callback, real: 0, parked: false };
    frames.set(id, entry);
    if (parked(name)) entry.parked = true;
    else entry.real = realRaf((time) => run(id, entry, time));
    return id;
  }
  function run(id, entry, time) {
    frames.delete(id);
    timedCall(entry.name, entry.callback, window, [time]);
  }
  window.requestAnimationFrame = (callback) => schedule("raf@" + site(), callback);
  window.cancelAnimationFrame = (id) => {
    const entry = frames.get(id);
    if (entry) {
      frames.delete(id);
      if (entry.real) realCancel(entry.real);
    } else realCancel(id);
  };
  function reschedule() {
    for (const [id, entry] of frames) {
      const park = parked(entry.name);
      if (park && !entry.parked) {
        realCancel(entry.real);
        entry.real = 0;
        entry.parked = true;
      } else if (!park && entry.parked) {
        entry.parked = false;
        entry.real = realRaf((time) => run(id, entry, time));
      }
    }
  }

  // ---- timers and scroll handlers ----------------------------------------
  window.setTimeout = (callback, ms, ...rest) => {
    if (typeof callback !== "function") return realSetTimeout(callback, ms, ...rest);
    const name = callback.__perfName || "timeout@" + site();
    return realSetTimeout(function () { return timedCall(name, callback, this, arguments); }, ms, ...rest);
  };
  window.setInterval = (callback, ms, ...rest) => {
    if (typeof callback !== "function") return realSetInterval(callback, ms, ...rest);
    const name = callback.__perfName || "interval@" + site();
    return realSetInterval(function () { return timedCall(name, callback, this, arguments); }, ms, ...rest);
  };

  const wrapped = new WeakMap();
  const realAdd = EventTarget.prototype.addEventListener;
  const realRemove = EventTarget.prototype.removeEventListener;
  const WATCHED = new Set(["scroll", "wheel", "resize", "pointermove", "mousemove", "touchmove"]);
  EventTarget.prototype.addEventListener = function (type, listener, options) {
    if (WATCHED.has(type) && typeof listener === "function") {
      let wrapper = wrapped.get(listener);
      if (!wrapper) {
        const name = listener.__perfName || type + "@" + site();
        wrapper = function () { return timedCall(name, listener, this, arguments); };
        wrapped.set(listener, wrapper);
      }
      return realAdd.call(this, type, wrapper, options);
    }
    return realAdd.call(this, type, listener, options);
  };
  EventTarget.prototype.removeEventListener = function (type, listener, options) {
    return realRemove.call(this, type, (listener && wrapped.get(listener)) || listener, options);
  };

  // ---- canvases and GPU ---------------------------------------------------
  const canvasKinds = new WeakMap();
  const canvases = new Set();
  const gpu = { webgl: [], webgpu: null, webgpuError: null };
  const realGetContext = HTMLCanvasElement.prototype.getContext;
  HTMLCanvasElement.prototype.getContext = function (kind, ...rest) {
    const context = realGetContext.call(this, kind, ...rest);
    if (context && !canvasKinds.has(this)) {
      canvasKinds.set(this, kind);
      canvases.add(new WeakRef(this));
      if ((kind === "webgl" || kind === "webgl2") && gpu.webgl.length < 8) {
        try {
          const info = context.getExtension("WEBGL_debug_renderer_info");
          gpu.webgl.push({
            kind,
            vendor: info ? context.getParameter(info.UNMASKED_VENDOR_WEBGL) : context.getParameter(context.VENDOR),
            renderer: info ? context.getParameter(info.UNMASKED_RENDERER_WEBGL) : context.getParameter(context.RENDERER),
          });
        } catch (error) {
          gpu.webgl.push({ kind, error: String(error) });
        }
      }
    }
    return context;
  };
  if (navigator.gpu?.requestAdapter) {
    const realRequest = navigator.gpu.requestAdapter.bind(navigator.gpu);
    navigator.gpu.requestAdapter = async (...args) => {
      const adapter = await realRequest(...args);
      if (adapter && !gpu.webgpu) {
        const info = adapter.info || {};
        gpu.webgpu = {
          vendor: info.vendor, architecture: info.architecture, device: info.device, description: info.description,
          fallback: Boolean(info.isFallbackAdapter ?? adapter.isFallbackAdapter),
        };
      }
      if (!adapter) gpu.webgpuError = "no adapter";
      return adapter;
    };
  } else gpu.webgpuError = "navigator.gpu missing";

  // ---- audio --------------------------------------------------------------
  const contexts = new Set();
  const audio = { created: 0, live: 0 };
  const finalized = new FinalizationRegistry(() => { audio.live -= 1; });
  const convolvers = new Set();
  const heldBuffers = new WeakMap();
  const Real = window.AudioContext || window.webkitAudioContext;
  if (Real) {
    const realResume = Real.prototype.resume;
    Real.prototype.resume = function () {
      return off.has("audio") ? Promise.resolve() : realResume.call(this);
    };
    class TrackedAudioContext extends Real {
      constructor(...args) {
        super(...args);
        contexts.add(this);
        const capacity = this.renderCapacity;
        if (capacity?.start) {
          try {
            capacity.addEventListener("update", (event) => {
              this.__perfLoad = { average: event.averageLoad, peak: event.peakLoad, underruns: event.underrunRatio };
            });
            capacity.start({ updateInterval: 1 });
          } catch {}
        }
        if (off.has("audio")) this.suspend();
      }
    }
    window.AudioContext = TrackedAudioContext;
    if (window.webkitAudioContext) window.webkitAudioContext = TrackedAudioContext;
    const base = window.BaseAudioContext?.prototype || Real.prototype;
    for (const key of Object.getOwnPropertyNames(base)) {
      if (!key.startsWith("create") || key === "createPeriodicWave" || key === "createBuffer") continue;
      const create = base[key];
      if (typeof create !== "function") continue;
      base[key] = function (...args) {
        const node = create.apply(this, args);
        audio.created += 1;
        audio.live += 1;
        finalized.register(node, 0);
        if (key === "createConvolver") convolvers.add(new WeakRef(node));
        return node;
      };
    }
    const bufferProperty = Object.getOwnPropertyDescriptor(ConvolverNode.prototype, "buffer");
    if (bufferProperty?.set) {
      Object.defineProperty(ConvolverNode.prototype, "buffer", {
        configurable: true,
        get() { return bufferProperty.get.call(this); },
        set(value) {
          if (off.has("reverb") && value) {
            heldBuffers.set(this, value);
            bufferProperty.set.call(this, null);
          } else bufferProperty.set.call(this, value);
        },
      });
      window.__rangePerfReverb = (silent) => {
        for (const reference of convolvers) {
          const node = reference.deref();
          if (!node) { convolvers.delete(reference); continue; }
          try {
            if (silent) {
              const buffer = bufferProperty.get.call(node);
              if (buffer) heldBuffers.set(node, buffer);
              bufferProperty.set.call(node, null);
            } else if (heldBuffers.has(node)) {
              bufferProperty.set.call(node, heldBuffers.get(node));
              heldBuffers.delete(node);
            }
          } catch {}
        }
      };
    }
  }
  function applyAudio() {
    for (const context of contexts) {
      if (context.state === "closed") continue;
      if (off.has("audio")) context.suspend();
      else if (context.__perfWasRunning) Real.prototype.resume.call(context);
    }
    window.__rangePerfReverb?.(off.has("reverb"));
  }
  const playoutBefore = new WeakMap();
  function audioState() {
    const list = [];
    for (const context of contexts) {
      if (context.state === "running") context.__perfWasRunning = true;
      const item = {
        state: context.state, baseLatency: context.baseLatency, outputLatency: context.outputLatency,
        sampleRate: context.sampleRate, load: context.__perfLoad,
      };
      const stats = context.playoutStats;
      if (stats) {
        const before = playoutBefore.get(context) || {};
        item.glitchEvents = stats.fallbackFramesEvents - (before.fallbackFramesEvents || 0);
        item.glitchMs = stats.fallbackFramesDuration - (before.fallbackFramesDuration || 0);
        playoutBefore.set(context, { fallbackFramesEvents: stats.fallbackFramesEvents, fallbackFramesDuration: stats.fallbackFramesDuration });
      }
      list.push(item);
    }
    return list;
  }

  // ---- layers to hide -----------------------------------------------------
  const style = document.createElement("style");
  style.textContent = GROUPS.map((group) =>
    `html[data-perf-off~="${group}"] [data-perf~="${group}"] { display: none !important; }`).join("\n");
  document.head.append(style);
  function applyOff() {
    document.documentElement.setAttribute("data-perf-off", [...off].join(" "));
    reschedule();
    applyAudio();
    for (const listener of listeners) listener();
  }

  // ---- frames, long tasks, long animation frames -------------------------
  let frameCount = 0, lastFrame = 0, worstGap = 0, gaps = [];
  function tick(time) {
    if (lastFrame) {
      const gap = time - lastFrame;
      worstGap = Math.max(worstGap, gap);
      gaps.push(gap);
    }
    lastFrame = time;
    frameCount += 1;
    realRaf(tick);
  }
  realRaf(tick);
  let longTasks = [];
  let animationFrames = [];
  try {
    new PerformanceObserver((list) => {
      for (const entry of list.getEntries()) {
        longTasks.push({
          ms: Math.round(entry.duration),
          container: entry.attribution?.[0] ? `${entry.attribution[0].containerType}:${entry.attribution[0].name}` : undefined,
        });
      }
    }).observe({ type: "longtask", buffered: true });
  } catch {}
  try {
    new PerformanceObserver((list) => {
      for (const entry of list.getEntries()) {
        const end = entry.startTime + entry.duration;
        animationFrames.push({
          ms: Math.round(entry.duration),
          blocking: Math.round(entry.blockingDuration),
          render: entry.renderStart ? Math.round(end - entry.renderStart) : 0,
          styleLayout: entry.styleAndLayoutStart ? Math.round(end - entry.styleAndLayoutStart) : 0,
          scripts: (entry.scripts || [])
            .slice()
            .sort((a, b) => b.duration - a.duration)
            .slice(0, 4)
            .map((script) => ({
              ms: Math.round(script.duration),
              forcedLayout: Math.round(script.forcedStyleAndLayoutDuration || 0),
              invoker: script.invoker,
              source: `${(script.sourceURL || "").replace(location.origin, "")}:${script.sourceCharPosition}`,
              fn: script.sourceFunctionName,
            })),
        });
      }
    }).observe({ type: "long-animation-frame", buffered: true });
  } catch {}

  // ---- what is on screen ----------------------------------------------------
  function sections() {
    const shown = [];
    for (const element of document.querySelectorAll("[data-perf-section]")) {
      const box = element.getBoundingClientRect();
      if (box.bottom > 0 && box.top < innerHeight) shown.push(element.getAttribute("data-perf-section"));
    }
    return shown;
  }
  function canvasList() {
    const list = [];
    for (const reference of canvases) {
      const canvas = reference.deref();
      if (!canvas) { canvases.delete(reference); continue; }
      if (!canvas.isConnected) continue;
      const box = canvas.getBoundingClientRect();
      list.push({
        kind: canvasKinds.get(canvas), w: canvas.width, h: canvas.height,
        css: `${Math.round(box.width)}x${Math.round(box.height)}`,
        onScreen: box.bottom > 0 && box.top < innerHeight && box.width > 0,
        fixed: getComputedStyle(canvas).position === "fixed" || getComputedStyle(canvas.parentElement || canvas).position === "fixed",
        perf: canvas.closest("[data-perf]")?.getAttribute("data-perf") || canvas.className.toString().slice(0, 40),
      });
    }
    return list;
  }

  // ---- reporting ----------------------------------------------------------
  const session = Math.random().toString(36).slice(2, 10);
  function send(record) {
    record.session = session;
    record.at = Date.now();
    record.page = location.pathname + location.search;
    fetch("/__perf", { method: "POST", body: JSON.stringify(record), keepalive: true, headers: { "content-type": "application/json" } }).catch(() => {});
  }
  const badge = document.createElement("div");
  badge.setAttribute("aria-hidden", "true");
  badge.style.cssText = "position:fixed;left:6px;bottom:6px;z-index:2147483647;font:10px/1 ui-monospace,monospace;color:#888;pointer-events:none;background:rgba(255,255,255,.7);padding:2px 4px;border-radius:3px";
  addEventListener("DOMContentLoaded", () => document.body.append(badge));

  let seconds = 0;
  let lastFps = 0;
  realSetInterval(() => {
    seconds += 1;
    const loops = {};
    let alive = 0;
    let scriptMs = 0;
    for (const [name, entry] of spent) {
      loops[name] = { ms: +entry.ms.toFixed(2), flushMs: +entry.flushMs.toFixed(2), calls: entry.calls };
      scriptMs += entry.ms + entry.flushMs;
      if (entry.calls >= 20) alive += 1;
    }
    spent = new Map();
    const sorted = gaps.slice().sort((a, b) => a - b);
    const record = {
      kind: "second",
      fps: frameCount,
      worstGap: Math.round(worstGap),
      p95Gap: sorted.length ? Math.round(sorted[Math.floor(sorted.length * 0.95)]) : null,
      longTasks,
      animationFrames,
      scriptMs: +scriptMs.toFixed(1),
      loops,
      aliveLoops: alive,
      parkedLoops: [...frames.values()].filter((entry) => entry.parked).map((entry) => entry.name),
      scrollY: Math.round(scrollY),
      scrollHeight: document.documentElement.scrollHeight,
      sections: sections(),
      dpr: devicePixelRatio,
      window: `${innerWidth}x${innerHeight}`,
      canvases: canvasList(),
      renderer: window.__blackHole?.renderer?.(),
      gpu,
      audio: audioState(),
      audioNodesCreated: audio.created,
      audioNodesLive: audio.live,
      visibility: document.visibilityState,
      focused: document.hasFocus(),
      heapMB: performance.memory ? Math.round(performance.memory.usedJSHeapSize / 1048576) : undefined,
      domNodes: seconds % 5 === 1 ? document.getElementsByTagName("*").length : undefined,
      off: [...off],
      userAgent: seconds % 10 === 1 ? navigator.userAgent : undefined,
    };
    audio.created = 0;
    lastFps = frameCount;
    frameCount = 0;
    worstGap = 0;
    gaps = [];
    longTasks = [];
    animationFrames = [];
    send(record);
    badge.textContent = `${record.fps} fps${off.size ? " · off: " + [...off].join(",") : ""}`;
    bisectTick();
  }, 1000);

  // One record on load: the machine.
  realSetTimeout(() => {
    const renderers = gpu.webgl.map((item) => item.renderer || "").join(" | ") + " " + (gpu.webgpu?.description || "");
    send({
      kind: "load",
      userAgent: navigator.userAgent,
      brands: navigator.userAgentData?.brands,
      platform: navigator.userAgentData?.platform,
      cores: navigator.hardwareConcurrency,
      memoryGB: navigator.deviceMemory,
      screen: `${screen.width}x${screen.height}`,
      window: `${innerWidth}x${innerHeight}`,
      dpr: devicePixelRatio,
      reducedMotion: matchMedia("(prefers-reduced-motion: reduce)").matches,
      gpu,
      softwareRenderer: /swiftshader|llvmpipe|software|basic render/i.test(renderers),
      off: [...off],
    });
  }, 4000);

  // ---- bisect: everything on, then each subsystem off, 4 s each -------------
  const bisect = params.get("bisect") === "1";
  const cases = [null, ...GROUPS];
  let bisectAt = -1, caseSecond = 0, caseFps = [], caseScript = [], startOff = new Set(off);
  function bisectTick() {
    if (!bisect || bisectAt >= cases.length) return;
    if (bisectAt < 0) {
      const playing = [...contexts].some((context) => context.state === "running");
      if (!playing || scrollY < innerHeight * 0.5) return;
      bisectAt = 0;
      setCase();
      return;
    }
    caseSecond += 1;
    // The first second settles; the next three are measured.
    if (caseSecond >= 2) {
      caseFps.push(lastFps);
    }
    if (caseSecond >= 4) {
      send({ kind: "bisect", case: cases[bisectAt] || "all on", fps: caseFps, meanFps: caseFps.reduce((a, b) => a + b, 0) / caseFps.length, scrollY: Math.round(scrollY) });
      bisectAt += 1;
      if (bisectAt < cases.length) setCase();
      else {
        off.clear();
        for (const name of startOff) off.add(name);
        applyOff();
        send({ kind: "bisect-done" });
      }
    }
  }
  function setCase() {
    caseSecond = 0;
    caseFps = [];
    off.clear();
    for (const name of startOff) off.add(name);
    if (cases[bisectAt]) off.add(cases[bisectAt]);
    applyOff();
  }

  window.__rangePerf = {
    frame: (name, callback) => schedule(name, callback),
    timed(name, callback) {
      callback.__perfName = name;
      return callback;
    },
    off: (name) => off.has(name),
    onChange(listener) {
      listeners.add(listener);
      return () => listeners.delete(listener);
    },
    set(names) {
      off.clear();
      for (const name of names) off.add(name);
      applyOff();
    },
  };
  if (off.size) addEventListener("DOMContentLoaded", applyOff);
  else document.documentElement.setAttribute("data-perf-off", "");
})();
