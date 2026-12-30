#!/usr/bin/env node
/**
 * Prints a markdown table of a team's open PRs: what each is waiting on, since
 * when, and the last human activity. Read-only.
 *
 * Run it like `npm run queue -- --team native` or `npm run queue -- --team all --json`.
 */
import { loadConfig, parseArgs, selectTeams } from "./config.mjs";
import { loadTeamRows } from "./queue.mjs";
import { ciLabel } from "./state.mjs";

const ago = (iso, now) => {
  const d = Math.floor((now - Date.parse(iso)) / 86400000);
  return d <= 0 ? "today" : `${d}d ago`;
};
const cell = (s) => String(s).replace(/\|/g, "\\|").replace(/\r?\n/g, " ");

function render(team, rows, now) {
  console.log(`## ${team.label}: ${rows.length} open PRs\n`);
  const counts = {};
  for (const r of rows) counts[r.waitingOn] = (counts[r.waitingOn] ?? 0) + 1;
  console.log(
    Object.entries(counts)
      .sort((a, b) => b[1] - a[1])
      .map(([k, v]) => `${v} ${k}`)
      .join(" · "),
  );
  console.log();
  console.log("| PR | Waiting on | Days | Last human activity | Next owner | CI | Lines | Threads | Title |");
  console.log("| --- | --- | ---: | --- | --- | --- | ---: | ---: | --- |");
  for (const r of rows) {
    const act = r.lastActivity ? `${ago(r.lastActivity.at, now)}: ${r.lastActivity.label}` : "none";
    const cells = [
      `[${r.repo.split("/")[1]}#${r.number}](${r.url})`,
      r.waitingOn,
      `${r.waitingDays}${r.approx ? "~" : ""}`,
      act,
      r.nextOwner,
      ciLabel(r, team.noPrCiRepos),
      r.size,
      r.unresolvedThreads,
      r.title,
    ];
    console.log(`| ${cells.map(cell).join(" | ")} |`);
  }
  console.log("\nDays = calendar days in the current state; `~` means the start is approximated from last human activity.\n");
}

const opts = parseArgs(process.argv.slice(2), { team: "list", config: "value", json: "flag", now: "value" });
const now = opts.now ? new Date(opts.now) : new Date();
const teams = selectTeams(loadConfig({ configPath: opts.config }), opts.team);
const out = {};
for (const team of teams) {
  out[team.name] = loadTeamRows(team, now);
  if (!opts.json) render(team, out[team.name], now);
}
if (opts.json) console.log(JSON.stringify(out, null, 2));
