// The page rhythm's state for the code pieces that live outside the rhythm
// component (the today's-syntax pieces after the collapse). The rhythm
// writes it on its ticks; the intro page reads it to animate those pieces.

export type CodeRhythmStep = {
  line: number;
  part: "condition" | "outcome" | "whole";
};

export type CodeRhythmCall = {
  example: { value: number; low: number; high: number };
  steps: CodeRhythmStep[];
  activeStep: number;
  landed: boolean;
  doneSteps: number;
  // 1 while the call runs; after the return, easing to 0 by the next call.
  pathFade: number;
};

export const codeRhythm = $state({
  // Which case line of the today's enum is lit, or -1.
  enumLine: -1,
  // How lit each case line of the today's enum still is, 0 to 1.
  enumFades: [] as number[],
  // How brightly each member of the today's construct is lit, 0 to 1.
  constructGlow: [] as number[],
  // The today's clamp call in progress.
  call: undefined as CodeRhythmCall | undefined,
  // The value shown on the today's clamp's returned result.
  shownResult: 10,
});
