// Names for the page's loops and handlers, for the local preview's
// performance telemetry (scripts/local-perf-agent.js, loaded only by the
// local preview server). Without the agent these are plain
// requestAnimationFrame and pass-throughs, and every switch reads "on".
//
// A tag is "group/part"; groups are the kill switches (?no=whirlpool,...),
// joined with "+" when a loop belongs to several, "layer" for the fixed
// window-sized canvases.

type Agent = {
  frame(name: string, callback: FrameRequestCallback): number;
  timed<T extends (...args: never[]) => unknown>(name: string, callback: T): T;
  off(name: string): boolean;
  onChange(listener: () => void): () => void;
};

function agent(): Agent | undefined {
  return typeof window === "undefined" ? undefined : (window as Window & { __rangePerf?: Agent }).__rangePerf;
}

export function frame(name: string, callback: FrameRequestCallback): number {
  const perf = agent();
  return perf ? perf.frame(name, callback) : requestAnimationFrame(callback);
}

export function timed<T extends (...args: never[]) => unknown>(name: string, callback: T): T {
  return agent()?.timed(name, callback) ?? callback;
}

export function perfOff(name: string): boolean {
  return agent()?.off(name) ?? false;
}

export function onPerfChange(listener: () => void): () => void {
  return agent()?.onChange(listener) ?? (() => {});
}
