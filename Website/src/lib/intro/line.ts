// 1 is Identity, 2 is Value. A zero leaves a silent beat between strikes.
export const openingLine = [1, 0, 2, 0] as const;
export const returningLine = [1, 2, 0, 1, 1, 2, 0, 0] as const;

// Direction rings halfway through each half of the returning phrase,
// in the rests after Value. Count from the line, even on a late entrance.
export const directionTicks = (lineTicks: number) => returningLine.length * lineTicks / 2;

export function directionOnset(lineTick: number, lineTicks: number) {
  const period = directionTicks(lineTicks);
  return lineTick % period === period / 2;
}

// A rest extends the trip to the next sounding side, including across
// the loop boundary. A repeated note stays on its own side.
export function linePosition(phrase: typeof openingLine | typeof returningLine, beat: number) {
  const phase = Math.max(0, beat) % phrase.length;
  let from = Math.floor(phase);
  while (!phrase[from]) from--;
  let to = from + 1;
  while (!phrase[to % phrase.length]) to++;
  const start = phrase[from] - 1;
  const end = phrase[to % phrase.length] - 1;
  return start + (end - start) * (phase - from) / (to - from);
}
