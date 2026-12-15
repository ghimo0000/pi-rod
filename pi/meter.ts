// Counter for pi-rod lanes (idea from the Freehand paper, arXiv 2612.02442).
// After every tool call it appends to the result a line of plain numbers, with no advice:
//   [counter] step 12 · context 41k/128k (32%) · 9 min elapsed of 45
// then the messages rod's board holds for this lane (NOTE, SYNC) and hasn't delivered yet.
// Time starts at PI_ROD_START (epoch seconds) and the limit is PI_LIMIT minutes, both set by rod.
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import type { ExtensionAPI } from "@earendil-works/pi-coding-agent";

// The board's lines for this lane after the cursor, each delivered once (see rod/rod.c, BOARD).
function board(): string[] {
  const dir = process.env.ROD_DIR, lane = process.env.ROD_LANE;
  if (!dir || !lane || !existsSync(`${dir}/board`)) return [];
  const cursorFile = `${dir}/run/${lane}.cursor`;
  let cursor = existsSync(cursorFile) ? Number(readFileSync(cursorFile, "utf8")) : 0;
  const messages: string[] = [];
  for (const line of readFileSync(`${dir}/board`, "utf8").split("\n")) {
    const [seq, , , to, type, , body] = line.split(" ");
    if (!line || Number(seq) <= cursor) continue;
    cursor = Number(seq);
    if (to === lane && (type === "NOTE" || type === "SYNC"))
      messages.push(`[board] ${readFileSync(`${dir}/${body}`, "utf8").trim()}`);
  }
  writeFileSync(cursorFile, String(cursor));
  return messages;
}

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
    const lines = [`[counter] step ${step} · ${context} · ${minutes} min elapsed of ${limit}`, ...board()];
    return { content: [...(event.content ?? []), { type: "text", text: `\n${lines.join("\n")}` }] };
  });
}
