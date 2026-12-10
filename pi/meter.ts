// Counter for pi-rod lanes (idea from the Freehand paper, arXiv 2612.02442).
// After every tool call it appends to the result a line of plain numbers, with no advice:
//   [counter] step 12 · context 41k/128k (32%) · 9 min elapsed of 45
// Time starts at PI_ROD_START (epoch seconds, set by run_pi in scripts/_common.sh);
// the limit is PI_LIMIT minutes, the same one that triggers the watchdog.
import type { ExtensionAPI } from "@earendil-works/pi-coding-agent";

export default function (pi: ExtensionAPI) {
  const start = Number(process.env.PI_ROD_START) || Math.floor(Date.now() / 1000);
  const limit = Number(process.env.PI_LIMIT) || 45;
  let step = 0;

  pi.on("turn_start", async () => {
    step += 1;
  });

  pi.on("tool_result", async (event, ctx) => {
    const minutes = Math.floor((Date.now() / 1000 - start) / 60);
    const u = ctx.getContextUsage();
    const k = (n: number) => `${Math.round(n / 1000)}k`;
    const context =
      u && u.tokens != null
        ? `context ${k(u.tokens)}/${k(u.contextWindow)} (${Math.round(u.percent ?? 0)}%)`
        : "context n/a";
    const line = `[counter] step ${step} · ${context} · ${minutes} min elapsed of ${limit}`;
    return { content: [...(event.content ?? []), { type: "text", text: `\n${line}` }] };
  });
}
