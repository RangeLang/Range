import { redirect } from "@sveltejs/kit";

// The introduction used to be a post: its old address leads to the new one.
export function GET({ url }) {
  redirect(308, `/introduction${url.search}`);
}
