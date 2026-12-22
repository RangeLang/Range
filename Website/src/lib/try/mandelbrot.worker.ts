import { createDeepView, renderDeep, stepLocalSolver } from "./mandelbrot";

// Two orbits, each kept across pauses: one is only heard, while the reader is
// still at the program; the other is the picture's, and goes on only while
// the picture is seen, so it is never found zoomed in already.
function orbit() {
  const angle = Math.random() * Math.PI * 2;
  return {
    view: createDeepView({
      width: 72, height: 28, centerX: -0.6, centerY: 0, zoom: 1.3, detail: 60, limit: 20000,
    }),
    momentum: { nx: 0, ny: 0, biasX: Math.cos(angle), biasY: Math.sin(angle) },
  };
}
const heard = orbit();
const seen = orbit();

self.onmessage = ({ data: { seconds, shown } }: MessageEvent<{ seconds: number; shown: boolean }>) => {
  const { view, momentum } = shown ? seen : heard;
  const frame = renderDeep(view);
  const saliency = stepLocalSolver(view, frame, seconds, momentum);
  self.postMessage({ text: frame.text, saliency, seconds, shown });
};
