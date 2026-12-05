// Where the introduction's parts are. A figure or text that another part
// needs to find puts its element here under a name, and the others ask for
// it by that name: the song for its figures, the ball of space for what it
// passes, the chip for the word it grows from, the reading text for the
// texts it softens. Nothing searches the page for them.
import type { Attachment } from "svelte/attachments";

export type PlaceName =
  // The one canvas that draws the paths over the figures.
  | "paths"
  // The first figures: identity to value (a line), the three forms (a
  // triangle) and the members (a square, or a pentagon); each with the stage
  // its path is drawn on.
  | "line"
  | "lineTrack"
  | "triangle"
  | "triangleStage"
  | "square"
  | "squareStage"
  // The code figures: Direction, Color and clamp, in the earlier spelling.
  | "enum"
  | "construct"
  | "function"
  // The collapse: its one point, then Thing, the newest shape (its code),
  // and the text after it.
  | "dot"
  | "thing"
  | "shapes"
  // The same code figures as Range writes them today.
  | "enumToday"
  | "constructToday"
  | "functionToday"
  // The whirlpool, and the processor after it.
  | "hole"
  | "processor"
  // #graph, the song's switch, in the graph at the top.
  | "graph"
  // The named texts: the opening sentence, and the statement after the
  // whirlpool.
  | "opening"
  | "understand";

// The parts there are several of: every text of the page.
export type PlacesName = "texts";

export class Places {
  #elements = new Map<PlaceName, Element>();
  #lists = new Map<PlacesName, Set<Element>>();

  get<T extends Element = HTMLElement>(name: PlaceName): T | undefined {
    return this.#elements.get(name) as T | undefined;
  }

  // Everything put among `name`, in the order it was put there (the page's).
  all<T extends Element = HTMLElement>(name: PlacesName): T[] {
    return [...(this.#lists.get(name) ?? [])] as T[];
  }

  // Puts the element it is attached to under `name`, for as long as it is
  // there: {@attach places.at("line")}.
  at(name: PlaceName): Attachment<Element> {
    return (element) => {
      this.#elements.set(name, element);
      return () => {
        if (this.#elements.get(name) === element) this.#elements.delete(name);
      };
    };
  }

  // Puts the element it is attached to among `name`, for as long as it is
  // there.
  among(name: PlacesName): Attachment<Element> {
    return (element) => {
      let list = this.#lists.get(name);
      if (!list) this.#lists.set(name, (list = new Set()));
      list.add(element);
      return () => list.delete(element);
    };
  }
}
