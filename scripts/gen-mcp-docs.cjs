// Generates the reference the MCP server hands to an AI (L4D2Lua\mcp\docs\*) from the same code the app's download buttons use (src/docexport.ts).
// Run:  node scripts/gen-mcp-docs.cjs [outDir]
const ts = require("typescript"), fs = require("fs"), path = require("path"), vm = require("vm");
const root = path.join(__dirname, "..");
const src = path.join(root, "src");
const out = process.argv[2] || path.join(root, "..", "..", "L4D2Lua", "mcp", "docs");
const cache = {};
function load(name) {
  if (cache[name]) return cache[name].exports;
  const code = ts.transpileModule(fs.readFileSync(path.join(src, name + ".ts"), "utf8"), { compilerOptions: { module: "CommonJS", target: "ES2020" } }).outputText;
  const mod = (cache[name] = { exports: {} });
  new vm.Script(code, { filename: name }).runInNewContext({ module: mod, exports: mod.exports, require: (p) => load(p.replace("./", "")), document: undefined, window: undefined });
  return mod.exports;
}
const { apiMarkdown, apiCount, cvarsJson, API_FILE } = load("docexport");
fs.mkdirSync(out, { recursive: true });
for (const scope of ["client", "server", "engine"]) fs.writeFileSync(path.join(out, API_FILE[scope]), apiMarkdown(scope));
fs.writeFileSync(path.join(out, "cvars.json"), cvarsJson());
fs.copyFileSync(path.join(root, "docs", "ai-guide.md"), path.join(out, "guide.md"));
console.log("client", apiCount("client"), "| server", apiCount("server"), "| engine", apiCount("engine"), "| guide + cvars.json ->", out);
