// The API reference as plain text, from the same data the Lua Doc and Console tabs show.
// Used by the Settings "download" buttons and by scripts/gen-mcp-docs.cjs (which feeds the MCP server).
import { docSections } from "./luadoc";
import { CVARS } from "./cvars_data";

export type ApiScope = "client" | "server" | "engine";

const FCVAR: [number, string][] = [[1, "UNREGISTERED"], [2, "DEVELOPMENTONLY"], [4, "GAMEDLL"], [8, "CLIENTDLL"], [16, "HIDDEN"], [32, "PROTECTED"], [64, "SPONLY"], [128, "ARCHIVE"], [256, "NOTIFY"], [512, "USERINFO"], [1024, "PRINTABLEONLY"], [4096, "NEVER_AS_STRING"], [8192, "REPLICATED"], [16384, "CHEAT"]];

const TITLES: Record<ApiScope, [string, string]> = {
  client: ["Volt client Lua API", "Functions available in every script run from Volt or the MCP (game, ent, netvar, cvar, cmd, engine, view, input, ui, draw, nav...). Runs inside left4dead2.exe on the game thread."],
  server: ["Volt server Lua API (sv.*)", "Natives of server.dll exposed as sv.<Class>.<Function>. Only works on a listen server you host with -insecure. `self` is an entity index for entity classes; nav areas and ladders are script handles."],
  engine: ["Engine interface (VEngineClient013)", "The 180 vtable slots of the client engine interface, with the evidence level for each name."],
};

export const API_FILE: Record<ApiScope, string> = { client: "api_client.md", server: "api_server.md", engine: "api_engine.md" };

export function apiMarkdown(scope: ApiScope): string {
  const [title, intro] = TITLES[scope];
  let text = `# ${title}\n\n${intro}\n\n`;
  for (const section of docSections()[scope]) {
    if (!section.rows.length && !section.note) continue;
    text += `## ${section.title}\n\n`;
    if (section.note) text += `${section.note}\n\n`;
    for (const row of section.rows) text += `- \`${row.sig}\`\n  ${String(row.desc).replace(/\n/g, " ")}\n`;
    text += "\n";
  }
  return text;
}

export function apiCount(scope: ApiScope): number {
  return docSections()[scope].reduce((n, s) => n + s.rows.length, 0);
}

export function cvarsRows() {
  return CVARS.map(([name, kind, def, flags, help, src]) => ({
    name,
    kind: kind === "v" ? "var" : "command",
    default: def,
    flags: FCVAR.filter(([bit]) => (flags ?? 0) & bit).map(([, label]) => label),
    help,
    from: [src & 1 ? "client" : null, src & 2 ? "engine" : null, src & 4 ? "server" : null].filter(Boolean),
  }));
}

export function cvarsJson(): string {
  return JSON.stringify(cvarsRows());
}

/** One markdown file with the guide, the three API references and a compact console catalog. */
export function everythingMarkdown(guide: string): string {
  const catalog = cvarsRows()
    .map((r) => `- \`${r.name}\` (${r.kind}${r.default !== null && r.kind === "var" ? `, default ${JSON.stringify(r.default)}` : ""}${r.flags.length ? `, ${r.flags.join(" ")}` : ""}, ${r.from.join("+")})${r.help ? ` ${String(r.help).replace(/\n/g, " ")}` : ""}`)
    .join("\n");
  return [guide.trim(), apiMarkdown("client").trim(), apiMarkdown("server").trim(), apiMarkdown("engine").trim(), `# Console variables and commands\n\n${catalog}`].join("\n\n---\n\n") + "\n";
}
