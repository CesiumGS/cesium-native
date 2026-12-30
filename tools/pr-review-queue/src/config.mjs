/**
 * Loads and validates the team configuration. Nothing else in this tool knows
 * about specific repositories or projects, so pointing it at another team is
 * a config change only.
 *
 * Precedence: an explicit `configPath`, then the `PR_QUEUE_CONFIG` environment
 * variable (a JSON string), then `config.json` next to package.json.
 */
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";

const DEFAULT_CONFIG_PATH = fileURLToPath(new URL("../config.json", import.meta.url));
const REPO_PATTERN = /^[\w.-]+\/[\w.-]+$/;

function fail(source, message) {
  throw new Error(`Invalid config (${source}): ${message}`);
}

/**
 * @param {unknown} raw Parsed JSON.
 * @param {string} source Where the config came from, for error messages.
 * @returns {Record<string, object>} Teams keyed by name, with defaults applied.
 */
export function parseConfig(raw, source = "config") {
  if (!raw || typeof raw !== "object" || !raw.teams || typeof raw.teams !== "object") {
    fail(source, 'expected an object with a "teams" object');
  }
  const names = Object.keys(raw.teams);
  if (names.length === 0) fail(source, '"teams" must contain at least one team');

  const teams = {};
  for (const name of names) {
    const t = raw.teams[name];
    const where = `teams.${name}`;
    if (!Array.isArray(t.repos) || t.repos.length === 0) fail(source, `${where}.repos must be a non-empty array`);
    for (const repo of t.repos) {
      if (typeof repo !== "string" || !REPO_PATTERN.test(repo)) fail(source, `${where}.repos has "${repo}", expected owner/name`);
    }
    const noPrCiRepos = t.noPrCiRepos ?? [];
    for (const repo of noPrCiRepos) {
      if (!t.repos.includes(repo)) fail(source, `${where}.noPrCiRepos has "${repo}", which is not in repos`);
    }
    if (t.project !== undefined) {
      const p = t.project;
      if (!p || typeof p.owner !== "string" || !Number.isInteger(p.number) || p.number < 1) {
        fail(source, `${where}.project must be { "owner": string, "number": positive integer }`);
      }
    }
    teams[name] = {
      name,
      label: t.label ?? name,
      repos: t.repos,
      noPrCiRepos,
      project: t.project ?? null,
      ignoredLogins: (t.ignoredLogins ?? []).map((l) => String(l).toLowerCase()),
    };
  }
  return teams;
}

/**
 * @param {{configPath?: string, env?: Record<string, string | undefined>}} [options]
 * @returns {Record<string, object>} Validated teams keyed by name.
 */
export function loadConfig({ configPath, env = process.env } = {}) {
  if (configPath) return parseConfig(JSON.parse(readFileSync(configPath, "utf8")), configPath);
  if (env.PR_QUEUE_CONFIG) return parseConfig(JSON.parse(env.PR_QUEUE_CONFIG), "PR_QUEUE_CONFIG");
  return parseConfig(JSON.parse(readFileSync(DEFAULT_CONFIG_PATH, "utf8")), DEFAULT_CONFIG_PATH);
}

/**
 * @param {Record<string, object>} teams Result of loadConfig.
 * @param {string[]} requested Team names from the command line; empty or "all" selects every team.
 * @returns {object[]} The selected teams.
 */
export function selectTeams(teams, requested) {
  const names = requested.length === 0 || requested.includes("all") ? Object.keys(teams) : requested;
  return names.map((n) => {
    if (!teams[n]) throw new Error(`Unknown team "${n}" (configured: ${Object.keys(teams).join(", ")})`);
    return teams[n];
  });
}

/**
 * Minimal shared argument parsing for the two command line tools.
 * @param {string[]} argv
 * @param {Record<string, "flag" | "value" | "list">} spec Option name (without --) to kind.
 */
export function parseArgs(argv, spec) {
  const out = {};
  for (const [k, kind] of Object.entries(spec)) out[k] = kind === "flag" ? false : kind === "list" ? [] : undefined;
  for (let i = 0; i < argv.length; i++) {
    const key = argv[i].replace(/^--/, "");
    const kind = argv[i].startsWith("--") ? spec[key] : undefined;
    if (!kind) throw new Error(`Unknown argument: ${argv[i]}`);
    if (kind === "flag") out[key] = true;
    else if (kind === "value" || kind === "list") {
      const v = argv[++i];
      if (v === undefined) throw new Error(`--${key} needs a value`);
      if (kind === "list") out[key].push(v);
      else out[key] = v;
    }
  }
  return out;
}
