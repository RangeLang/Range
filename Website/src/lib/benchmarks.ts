import benchmarkData from "../../public/benchmarks.json";

export type BenchmarkResult = {
  language: string;
  milliseconds: number;
};

export type Benchmark = {
  name: string;
  leaf?: string;
  description?: string;
  scale: string;
  axisMax: number;
  results: (BenchmarkResult | [string, number])[];
  note?: string;
  href?: string;
  implementations?: { language: string; filename: string; syntax: string; source: string }[];
};

export const data: any = benchmarkData;
export const githubUrl = "https://github.com/RangeLang/Range";





export function slug(value: string): string {
  return value.toLowerCase().replaceAll(" ", "-");
}

export function formatWorkload(count: number): string {
  if (count >= 1_000_000) return `${Number.isInteger(count / 1_000_000) ? count / 1_000_000 : (count / 1_000_000).toFixed(1)}m`;
  if (count >= 1_000) return `${Number.isInteger(count / 1_000) ? count / 1_000 : (count / 1_000).toFixed(1)}k`;
  return String(count);
}

export function formatMemory(kilobytes: number): string {
  return kilobytes >= 1024 ? `${(kilobytes / 1024).toFixed(1)} MB` : `${kilobytes} KB`;
}

export function completedCategories(): any[] {
  return data.categories
    .map((category: any) => ({
      ...category,
      subcategories: category.subcategories
        .map((subcategory: any) => ({ ...subcategory, leaves: subcategory.leaves.filter((leaf: any) => leaf.results.length > 0) }))
        .filter((subcategory: any) => subcategory.leaves.length > 0),
    }))
    .filter((category: any) => category.subcategories.length > 0);
}

export function benchmarkRecords(): any[] {
  return data.categories.flatMap((category: any) =>
    category.subcategories.flatMap((subcategory: any) =>
      subcategory.leaves.map((leaf: any) => ({ category, subcategory, leaf })),
    ),
  );
}

export function benchmarkFromLeaf(subcategory: string, leaf: any): Benchmark {
  return {
    name: subcategory,
    leaf: leaf.name,
    description: leaf.description,
    scale: `${formatWorkload(leaf.workload.count)} ${leaf.workload.unit} · ${data.configuration.runs} runs`,
    axisMax: Math.max(leaf.axisMaxMilliseconds, 1),
    implementations: leaf.implementations,
    href: `/benchmarks/${leaf.id}`,
    results: leaf.results.map((result: any) => ({ language: result.language, milliseconds: result.wallMilliseconds })),
  };
}

// Range code is highlighted from the compiler's roles and the shared
// colours: see src/lib/range-render.ts. These keep the old names working.
export { escapeHtml } from "$lib/range-render";
import { renderRange } from "$lib/range-render";

export function highlightRange(
  source: string,
  indexedKeywords: ReadonlySet<string> = new Set(),
): string {
  return renderRange(source, indexedKeywords);
}
