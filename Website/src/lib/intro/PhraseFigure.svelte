<script lang="ts">
  import { getContext, onMount } from "svelte";
  import { Play, Pause, Shuffle, Copy, Minus, Plus, RotateCcw, X } from "@lucide/svelte";
  import { RANGE_SOUND_MANAGER_CONTEXT, type RangeSoundManager, type RangeSoundRoute } from "$lib/audio/sound-manager";
  import { world } from "./nested.js";

  let canVerify = $state(false);
  const sound = getContext<RangeSoundManager>(RANGE_SOUND_MANAGER_CONTEXT);
  type Moment = { id: number; time: number; notes: number[]; world: ReturnType<ReturnType<typeof world>["snapshot"]> };
  let canvas: HTMLCanvasElement;
  let field: HTMLInputElement;
  let scene: ReturnType<typeof world>;
  let route: RangeSoundRoute | undefined;
  let level = $state(0), zoom = $state(1);
  let notes = $state.raw([62, 66, 69]);
  let input = $state("[62, 66, 69]");
  let playing = $state(false), listening = $state(false);
  let time = $state(0), feedback = $state("");
  let moments = $state.raw<Moment[]>([]);
  let serial = 0, last = 0, single = false;
  function readNotes(text: string): number[] | undefined {
    try {
      const pitches = JSON.parse(text);
      if (Array.isArray(pitches) && pitches.length === 3 &&
          pitches.every(n => Number.isInteger(n) && n >= 0 && n < 128)) return pitches;
    } catch { /* Keep the last complete phrase while editing. */ }
  }
  const valid = $derived(readNotes(input) !== undefined);
  const voices = new Set<OscillatorNode>();
  function quiet() {
    for (const voice of voices) voice.stop();
    voices.clear();
  }
  function bell(note: number, delay = 0) {
    if (!route) return;
    const ctx = route.audioContext, start = ctx.currentTime + delay;
    const hz = 440 * 2 ** ((note - 69) / 12);
    for (const [m, volume] of [[1, .19], [2.003, .06], [3.01, .02]]) {
      if (hz * m >= ctx.sampleRate / 2) continue;
      const gain = ctx.createGain(), voice = ctx.createOscillator();
      voice.frequency.value = hz * m;
      gain.gain.setValueAtTime(0, start);
      gain.gain.linearRampToValueAtTime(volume, start + .009);
      gain.gain.exponentialRampToValueAtTime(.0001, start + .65 / Math.sqrt(m));
      voice.connect(gain); gain.connect(route.input);
      voice.start(start); voice.stop(start + .68);
      voices.add(voice);
      voice.onended = () => voices.delete(voice);
    }
  }
  function bar() {
    if (!listening) return;
    notes.forEach((n,i) => { if (i*450 >= time - 45) bell(n, Math.max(0, i*450 - time)/1000) });
  }
  function pause() { playing = false; listening = false; quiet() }
  async function play(once: boolean, note?: number) {
    pause();
    const ctx = await sound.resume();
    if (!ctx) { feedback = "Sound is unavailable."; return }
    route ??= sound.register("phrase", .085);
    sound.setEnabled(true);
    if (!route) { feedback = "Sound is unavailable."; return }
    if (note !== undefined) { time = note*450; bell(notes[note]); return }
    single = once; playing = true; listening = true; time = 0; last = performance.now(); bar();
  }
  function edit() {
    pause(); feedback = "";
    notes = readNotes(input) ?? notes;
  }
  async function verify() {
    const text = JSON.stringify(notes);
    try {
      const reply = await fetch("/phrase", {method:"POST", headers:{"Content-Type":"application/json"},body:text});
      if (!reply.ok) throw new Error();
      const result = await reply.json();
      if (text === JSON.stringify(notes) && valid)
        feedback = JSON.stringify(result) === text ? "Range returned [" + result.join(", ") + "]." : "Range returned different notes.";
    } catch { feedback = "The local Range example is unavailable." }
  }
  async function copy() {
    try { await navigator.clipboard.writeText(input); feedback = "Copied." }
    catch { field.select(); feedback = "Copy the selected notes." }
  }
  function save() {
    moments = [{ id: ++serial, time, notes, world: scene.snapshot() }, ...moments];
  }
  function restore(moment: Moment) {
    pause(); time = moment.time; notes = moment.notes;
    input = "[" + notes.join(", ") + "]"; feedback = ""; scene.restore(moment.world);
  }
  onMount(() => {
    canVerify = location.origin === "http://127.0.0.1:4180";
    scene = world(canvas, (scale: number, index: number) => { zoom = scale; level = index });
    playing = !matchMedia("(prefers-reduced-motion: reduce)").matches;
    let frame = 0;
    function tick(now: number) {
      const dt = Math.max(0, now-last);
      last = now;
      if (playing) {
        time += dt;
        if (time >= 1800) {
          if (single) { time = 0; pause() }
          else { time %= 1800; bar() }
        }
      }
      scene.frame(time,notes,dt);
      frame = requestAnimationFrame(tick);
    }
    const observer = new IntersectionObserver(([entry]) => {
      cancelAnimationFrame(frame);
      if (entry.isIntersecting) { last = performance.now(); frame = requestAnimationFrame(tick) }
      else if (listening) pause();
    });
    observer.observe(canvas);
    const off = sound.subscribe(enabled => { if (!enabled) { quiet(); listening = false } });
    function visibility() { if (document.hidden) pause() }
    document.addEventListener("visibilitychange",visibility);
    return () => {
      cancelAnimationFrame(frame); observer.disconnect(); scene.dispose();
      document.removeEventListener("visibilitychange",visibility);
      off(); pause(); route?.dispose();
    };
  });
</script>

<div class="figure" id="runs">
  <div class="notes">
    <input bind:this={field} aria-label="Three MIDI notes as JSON" aria-invalid={!valid}
      value={input} oninput={e => {input=e.currentTarget.value;edit()}} onkeydown={e => {if (valid && e.key==="Enter") play(true)}} />
    <button aria-label="Copy JSON" disabled={!valid} onclick={copy}><Copy size={15}/></button>
    <button disabled={!valid} onclick={() => play(true)}>Play once</button>
    {#if canVerify}<button disabled={!valid} onclick={verify}>Verify in Range</button>{/if}
  </div>
  <output class="message">{valid ? feedback : "Use three whole numbers from 0 to 127 in brackets."}</output>
  <div class="space">
    <canvas bind:this={canvas} aria-label="Nested cubes. Select a cube to enter. Drag to turn. Pinch or Option-scroll to zoom."></canvas>
    <div class="zoom">
      <button onclick={() => scene.zoom(1.5)} aria-label="Zoom in"><Plus size={16}/></button>
      <button onclick={() => scene.zoom(1/1.5)} aria-label="Zoom out"><Minus size={16}/></button>
      <button onclick={() => scene.reset()} aria-label="Fit program"><RotateCcw size={14}/></button>
    </div>
  </div>
  <div class="levels">
    {#each ["Program","Function","Line"] as name, i}
      <button aria-pressed={level === i} onclick={() => scene.level(i)}>{name}</button>
    {/each}
    <span>{zoom.toFixed(1)}×</span>
  </div>
  <div class="transport">
    <button disabled={!valid} onclick={() => listening ? pause() : play(false)}>
      {#if listening}<Pause size={14}/> Stop{:else}<Play size={14}/> Play{/if}
    </button>
    <button aria-label={playing?"Pause animation":"Resume animation"} onclick={() => {if(playing) pause();else {single=false;playing=true}}}>
      {#if playing}<Pause size={14}/>{:else}<Play size={14}/>{/if}
    </button>
    <input type="range" aria-label="Time in the phrase" min="0" max="1799" value={Math.floor(time)}
      oninput={e => { pause(); time = e.currentTarget.valueAsNumber }} />
    <span>{(time/1000).toFixed(2)} s</span>
    <button aria-label="Scatter" onclick={() => scene.scatterAgain(crypto.getRandomValues(new Uint32Array(1))[0])}><Shuffle size={16}/></button>
  </div>
  <div class="beats">
    {#each notes as pitch, i}
      <button disabled={!valid} aria-label={"Play note " + pitch} class:active={i === Math.floor(time/450)} onclick={() => play(false,i)}>{pitch}</button>
    {/each}
    <span class:active={time >= 1350}>rest</span>
    <button onclick={save} disabled={!valid}>Save this NOW</button>
  </div>
  {#each moments as m (m.id)}
    <div class="moment">
      <button onclick={() => restore(m)}>↶ {Math.round(m.time)} ms　[{m.notes.join(", ")}]　{m.world.camera.zoom.toFixed(1)}×</button>
      <button aria-label="Remove moment" onclick={() => moments = moments.filter(item => item !== m)}><X size={14}/></button>
    </div>
  {/each}
</div>

<style>
  .figure { display:grid; justify-items:center; width:100%; color:var(--ink); font:14px var(--font-range-sans); }
  .figure > div { display:flex; align-items:center; justify-content:center; gap:clamp(6px,2vw,22px); flex-wrap:wrap }
  button, input { border:0; padding:5px 0; background:none; color:inherit; font:inherit }
  button { display:inline-flex; gap:5px; align-items:center; cursor:pointer; min-height:36px }
  button:disabled {opacity:.4; cursor:default}
  .message { min-height:24px; font:14px var(--font-range-serif); color:var(--range) }
  .notes input { font:clamp(17px,4vw,26px) var(--font-geist-mono); width:15ch; text-align:center; border-bottom:1px solid var(--line) }
  .notes input[aria-invalid=true] { border-color:var(--error) }
  .space { position:relative; width:min(100%,740px); height:clamp(240px,min(68vw,53svh),540px); }
  canvas { width:100%; height:100%; display:block; touch-action:pan-y; cursor:grab }
  .zoom { position:absolute; right:2%; bottom:5%; display:grid; justify-items:center }
  .zoom button {width:30px; justify-content:center}
  .levels span,.transport span,.beats,.moment {font:13px var(--font-geist-mono); color:var(--muted)}
  .levels span {width:6ch}
  .beats button:last-child {font:14px var(--font-range-sans);color:var(--ink)}
  .transport { width:min(100%,470px) }
  input[type=range] { appearance:none; height:24px; flex:1; width:0; min-width:65px; accent-color:var(--range); cursor:pointer }
  input[type=range]::-webkit-slider-runnable-track {height:3px; background:var(--muted); border-radius:3px}
  input[type=range]::-webkit-slider-thumb {appearance:none; width:13px; height:13px; border-radius:50%; margin-top:-5px; background:var(--range)}
  input[type=range]::-moz-range-track {height:3px; background:var(--muted)}
  input[type=range]::-moz-range-thumb {border:0; background:var(--range)}
  button:hover,button[aria-pressed=true],.active,.beats button:last-child:hover {color:var(--range)}
  @media(max-width:540px) { .figure { font-size:13px } .notes { max-width:260px } .figure > div { column-gap:14px } }
</style>
