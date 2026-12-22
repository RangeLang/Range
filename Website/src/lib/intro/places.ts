// Where the introduction's parts are. A figure or text that another part
// needs to find puts its element here under a name, and the others ask for
// it by that name: the song for its figures, the ball of space for what it
// passes, the chip for the word it grows from. The texts are here too, for the
// reading text to soften. Nothing searches the page for them.
import { createAttachmentKey, type Attachment } from "svelte/attachments";
import { SvelteMap } from "svelte/reactivity";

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
  | "thingPairs"
  | "shapes"
  // The same code figures as Range writes them today.
  | "enumToday"
  | "constructToday"
  | "functionToday"
  // The whirlpool, the returning triangle and the processor.
  | "hole"
  | "returningTriangle"
  | "macroExample"
  | "macroResult"
  | "requirement"
  | "requirementText"
  | "phrase"
  | "graphQuestion"
  | "viewGraph"
  | "graphIntro"
  | "processor"
  // Get Range, after the macro: space closes as it comes to the middle.
  | "download"
  | "downloadPin"
  // #graph, the song's switch, in the graph at the top.
  | "graph"
  // The named texts: the opening sentence, and the statement after the
  // whirlpool.
  | "opening"
  | "understand"
  | "metaprogramming"
  | "macros";

// A text of the page, as the reading text sees it: where it is (its element),
// what it is to the page, and how to soften it at the window's ends (a CSS
// mask, or none).
export type PlacedText = {
  element: Element;
  name?: PlaceName;
  soften: (mask: string | undefined) => void;
};

export class Places {
  #elements = new Map<PlaceName, Element>();
  #texts = new Set<PlacedText>();
  // The mask each text is softened by now, if any.
  #masks = new SvelteMap<PlacedText, string>();

  get<T extends Element = HTMLElement>(name: PlaceName): T | undefined {
    return this.#elements.get(name) as T | undefined;
  }

  // Every text of the page, in the order they were placed (the page's).
  get texts(): PlacedText[] {
    return [...this.#texts];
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

  // What makes a Text one of the page's texts, spread on it:
  // <Text {...places.text("opening")}>. It joins the texts for as long as it
  // is there, under its name if it has one (and in the places too), and is
  // softened by the mask the reading text gives it.
  text(name?: PlaceName) {
    const masks = this.#masks;
    const text: PlacedText = {
      element: undefined!,
      name,
      soften: (mask) => {
        if (mask === undefined) masks.delete(text);
        else masks.set(text, mask);
      },
    };
    const join: Attachment<Element> = (element) => {
      text.element = element;
      this.#texts.add(text);
      const leave = name ? this.at(name)(element) : undefined;
      return () => {
        this.#texts.delete(text);
        masks.delete(text);
        leave?.();
      };
    };
    return {
      get mask() {
        return masks.get(text);
      },
      "data-text": name,
      [createAttachmentKey()]: join,
    };
  }
}
