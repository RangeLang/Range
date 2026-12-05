// What Introduction gives its parts: where each of them is (places) and the
// song they play in. Introduction makes both while it is being made.
import { getContext, setContext } from "svelte";
import { Places } from "./places";
import { createSong, type MemberShape, type Song } from "./song.svelte";

export type Introduction = {
  places: Places;
  song: Song;
};

const INTRODUCTION = Symbol("introduction");

export function createIntroduction({ members }: { members: MemberShape }): Introduction {
  const places = new Places();
  const introduction = { places, song: createSong({ places, members }) };
  setContext(INTRODUCTION, introduction);
  return introduction;
}

export function getIntroduction() {
  return getContext<Introduction | undefined>(INTRODUCTION);
}
