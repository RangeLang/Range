import { returningLine } from "./line";

// Follow Math.clamp in Range/Core/Math.range:
//   low > high -> diagnostic(message: "clamp: low is above high")
//   value < low -> return low
//   value > high -> return high
//   return value
// One step of a call, in the order it really runs: a condition being
// evaluated, the outcome of a condition that held, or the final return.
type FunctionStep = {
  line: number; // 0 to 3: which body line
  part: "condition" | "outcome" | "whole";
  holds?: boolean;
  returns?: number;
};

function runClamp(example: { value: number; low: number; high: number }) {
  const { value, low, high } = example;
  const path: FunctionStep[] = [];
  const checks = [
    { holds: low > high, returns: undefined },
    { holds: value < low, returns: low },
    { holds: value > high, returns: high },
  ];
  for (const [line, check] of checks.entries()) {
    path.push({ line, part: "condition", holds: check.holds });
    if (check.holds) {
      path.push({ line, part: "outcome", returns: check.returns });
      return { example, steps: path };
    }
  }
  path.push({ line: 3, part: "whole", returns: value });
  return { example, steps: path };
}

const calls = [
  runClamp({ value: -3, low: 0, high: 10 }),
  runClamp({ value: 7, low: 0, high: 10 }),
  runClamp({ value: 12, low: 0, high: 10 }),
];

// One example per full phrase, from its Identity. Every step of a call is
// struck, a step apart: the low example is three strikes, the others four.
export function clampEntrance(lineTick: number, lineTicks: number) {
  const period = returningLine.length * lineTicks;
  return lineTick % period === 0 ? lineTick : undefined;
}

export function clampFrame(tick: number, lineTicks: number) {
  const stepTicks = lineTicks / 3;
  const period = returningLine.length * lineTicks;
  const cycle = calls.length * period;
  const phase = (tick % cycle + cycle) % cycle;
  const run = calls[Math.floor(phase / period)];
  const localTick = phase % period;
  const index = Math.floor(localTick / stepTicks);
  const activeStep = index < run.steps.length ? index : -1;
  const end = run.steps.length * stepTicks;
  return {
    ...run,
    activeStep,
    doneSteps: Math.min(index, run.steps.length),
    landed: index >= run.steps.length - 1,
    strike: localTick % stepTicks === 0 ? run.steps[index] : undefined,
    sinceEnd: localTick - end,
    rest: period - end,
  };
}
