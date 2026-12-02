<script lang="ts">
  import CodeBlock from "$lib/components/CodeBlock.svelte";
  import CollapseFigure from "$lib/components/CollapseFigure.svelte";
  import EssayPage from "$lib/components/EssayPage.svelte";
  import FibonacciSphereShader from "$lib/components/FibonacciSphereShader.svelte";

  const triangle = `@shape
Triangle {
    let a: Point
    let b: Point
    let c: Point
}`;

  const fan = `@shape
Fan {
    let center: Point
    let rim: Array<Point>

    // One triangle for every neighbouring pair on the rim,
    // all sharing the centre.
    triangles {
        let all: Array<Triangle>
        for index in 0..<rim.count {
            let next: (index + 1) % rim.count
            all.append(Triangle(a: center, b: rim[index], c: rim[next]))
        }
        return all
    }
}`;

  const collapse = `@shape
Cone {
    let base: Fan
    let height: Float

    // The shared point leaves the plane. Nothing else is written:
    // every triangle already names it, so every triangle follows.
    apex { return base.center + Vector(x: 0, y: height, z: 0) }
}`;

  const sphere = `@shape
Sphere {
    let radius: Float
    let rings: Int
    let sides: Int

    // Two collapsed points, the poles, and rings of triangles
    // between them. More rings, rounder sphere; the same rule.
}`;

  const universal = `@shape     Triangle { let a: Point;  let b: Point;  let c: Point }
@equatable Point    { let x: Float;  let y: Float;  let z: Float }
@component Badge    { let label: String }
@command   Build    { let target: String }`;
</script>

{#snippet heroShader()}
  <FibonacciSphereShader />
{/snippet}

<EssayPage
  title="Intro to Range 2"
  description="A triangle, one shared point, and a hollow solid"
  category="Introduction"
  date="December 1, 2026"
  {heroShader}
  heroShaderOpacity={1}
>
  <div class="introBody">
    <section>
      <p>
        The first introduction ended with macros: declarations that read other
        declarations and give back graph. This one starts somewhere smaller, with
        three points, and follows them until they close into a solid. Every step
        is one more shape built from the one before, and nothing new has to be
        invented along the way.
      </p>

      <p class="draftNote">
        <span class="accentTerm">@shape</span> is a design we are working
        toward, not something the compiler builds yet. The code on this page
        shows where the language is heading, and its details may change.
      </p>

      <CollapseFigure />

      <h2>A triangle</h2>
      <p>
        Three points are the least it takes to enclose anything. A triangle is
        flat, it always lies in one plane, and every surface a GPU draws is made
        of them in the end. In Range it is a declaration with three points and a
        macro that says what those points mean.
      </p>
      <CodeBlock source={triangle} syntax="range" label="One triangle" />

      <h2>A fan</h2>
      <p>
        Put more triangles around one point and let each share an edge with its
        neighbour. With eight it is an octagon; with enough it reads as a disc.
        The fan never stores its triangles. It holds a centre and a rim, and the
        triangles are what those two give when you ask.
      </p>
      <CodeBlock source={fan} syntax="range" label="Triangles around one point" />

      <h2>The collapse</h2>
      <p>
        Now pull the shared point out of the plane. Every triangle already names
        it, so every triangle follows, and the flat fan folds into a cone or a
        pyramid. Its inside is empty. Nothing was filled in; the edges simply all
        lead to one place. That is the whole trick of this chapter: a solid is a
        surface whose edges collapse into points.
      </p>
      <CodeBlock source={collapse} syntax="range" label="Lifting the shared point" />

      <h2>Closing it</h2>
      <p>
        One collapsed point leaves the base open. Collapse the other side into a
        second point and the surface closes: two cones joined at the rim. Add
        rings of triangles between the two points and the shape rounds out. A
        sphere is the same rule applied enough times, with its two poles as the
        points everything collapses into.
      </p>
      <CodeBlock source={sphere} syntax="range" label="Two points and rings between them" />
    </section>

    <section>
      <h2>One kind of node</h2>
      <p>
        Look back at the code. Triangle, Fan, Cone and Sphere are written the
        same way: a name, a block, and a macro above it. That is not special to
        shapes. Every declaration in Range is the same node, an identity with a
        block of members. What it is comes from the macro written on it.
      </p>
      <CodeBlock source={universal} syntax="range" label="The same node, four meanings" />
      <p>
        <span class="accentTerm">@shape</span> makes a node a surface you can
        draw. <span class="accentTerm">@equatable</span> makes it comparable,
        <span class="accentTerm">@component</span> makes it a piece of
        interface, <span class="accentTerm">@command</span> makes it something
        you can run. The compiler has one thing to understand, and each macro
        adds its meaning through the same <span class="accentTerm">#graph</span>
        the first introduction showed.
      </p>
      <p>
        So the language grows the way the sphere did: one small rule, applied
        again, until the result looks like something new.
      </p>
    </section>
  </div>
</EssayPage>

<style>
  .accentTerm {
    color: var(--range);
  }

  .introBody.introBody :global(p),
  .introBody.introBody :global(ul) {
    color: oklch(0.4 0.004 255);
    font-size: 15px;
    line-height: 1.75;
  }

  .introBody.introBody :global(p + p) {
    margin-top: 24px;
  }

  .introBody.introBody :global(h2) {
    margin: 64px 0 18px;
    font-size: clamp(22px, 3vw, 28px);
  }

  .introBody :global(range-code-block) {
    margin: 36px 0 0;
  }

  .introBody.introBody .draftNote {
    margin-top: 24px;
    padding-left: 14px;
    border-left: 2px solid var(--range);
    font-size: 14px;
  }
</style>
