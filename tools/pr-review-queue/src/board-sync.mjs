#!/usr/bin/env node
/**
 * Syncs a team's PR review state into its GitHub Project fields. Dry run
 * unless `--apply` is passed. Only writes the fields listed in FIELDS; it never
 * touches Status or any other existing field.
 *
 * Run it like `npm run sync -- --team native` (dry run) or
 * `npm run sync -- --team native --apply`. On the first run against a project,
 * add `--create-fields`. Add `--add-missing` to also add open PRs that are not
 * on the project yet (they get an empty Status).
 */
import { execFileSync } from "node:child_process";
import { loadConfig, parseArgs, selectTeams } from "./config.mjs";
import { loadTeamRows } from "./queue.mjs";
import { ciLabel, WAITING_ON_STATES } from "./state.mjs";

const CI_OPTIONS = ["success", "failure", "pending", "no checks", "no PR CI"];
const CI_ALIASES = { error: "failure", expected: "pending" };

// `value` is the desired field value for a classified PR row.
const FIELDS = [
  { name: "Waiting On", type: "SINGLE_SELECT", options: WAITING_ON_STATES, value: (r) => r.waitingOn },
  { name: "Days Waiting", type: "NUMBER", value: (r) => r.waitingWorkingDays },
  { name: "Waiting Since", type: "DATE", value: (r) => r.since.slice(0, 10) },
  { name: "Last Human Activity", type: "DATE", value: (r) => r.lastActivity?.at.slice(0, 10) ?? null },
  { name: "Last Activity", type: "TEXT", value: (r) => r.lastActivity?.label ?? null },
  { name: "Next Owner", type: "TEXT", value: (r) => r.nextOwner },
  {
    name: "CI",
    type: "SINGLE_SELECT",
    options: CI_OPTIONS,
    value: (r, team) => {
      const label = ciLabel(r, team.noPrCiRepos);
      return CI_ALIASES[label] ?? label;
    },
  },
  { name: "Lines Changed", type: "NUMBER", value: (r) => r.size },
  { name: "Unresolved Threads", type: "NUMBER", value: (r) => r.unresolvedThreads },
];

function gh(args) {
  return execFileSync("gh", args, { encoding: "utf8", maxBuffer: 128 * 1024 * 1024 });
}

function gql(query, vars = {}) {
  const args = ["api", "graphql", "-f", `query=${query}`];
  for (const [k, v] of Object.entries(vars)) if (v != null) args.push(typeof v === "number" ? "-F" : "-f", `${k}=${v}`);
  return JSON.parse(gh(args));
}

function loadProject({ owner, number }) {
  const { data } = gql(
    `query($owner:String!,$n:Int!){organization(login:$owner){projectV2(number:$n){
      id title viewerCanUpdate
      fields(first:60){nodes{... on ProjectV2FieldCommon{id name dataType} ... on ProjectV2SingleSelectField{options{id name}}}}
    }}}`,
    { owner, n: number },
  );
  const p = data.organization.projectV2;
  const fields = new Map(p.fields.nodes.map((f) => [f.name, f]));
  return { id: p.id, title: p.title, canUpdate: p.viewerCanUpdate, fields };
}

const valueFragment =
  "... on ProjectV2ItemFieldSingleSelectValue{name} ... on ProjectV2ItemFieldTextValue{text} ... on ProjectV2ItemFieldNumberValue{number} ... on ProjectV2ItemFieldDateValue{date}";

function loadItems({ owner, number }) {
  const aliases = FIELDS.map((f, i) => `f${i}:fieldValueByName(name:${JSON.stringify(f.name)}){${valueFragment}}`).join(" ");
  const items = [];
  let cursor = null;
  do {
    const { data } = gql(
      `query($owner:String!,$n:Int!,$cursor:String){organization(login:$owner){projectV2(number:$n){
        items(first:100,after:$cursor){pageInfo{hasNextPage endCursor} nodes{
          id isArchived
          content{__typename ... on PullRequest{number state repository{nameWithOwner}}}
          ${aliases}
        }}
      }}}`,
      { owner, n: number, cursor },
    );
    const page = data.organization.projectV2.items;
    items.push(...page.nodes);
    cursor = page.pageInfo.hasNextPage ? page.pageInfo.endCursor : null;
  } while (cursor);
  return items.filter((i) => i.content?.__typename === "PullRequest" && !i.isArchived);
}

const currentValue = (v) => (v ? (v.name ?? v.text ?? v.number ?? v.date ?? null) : null);
const same = (a, b) => (a == null && b == null) || (a != null && b != null && String(a) === String(b));

function fieldMutation(alias, projectId, itemId, field, value) {
  const common = `projectId:"${projectId}",itemId:"${itemId}",fieldId:"${field.id}"`;
  if (value == null) return `${alias}:clearProjectV2ItemFieldValue(input:{${common}}){clientMutationId}`;
  let v;
  if (field.dataType === "SINGLE_SELECT") v = `{singleSelectOptionId:"${field.options.find((o) => o.name === value).id}"}`;
  else if (field.dataType === "NUMBER") v = `{number:${Number(value)}}`;
  else if (field.dataType === "DATE") v = `{date:"${value}"}`;
  else v = `{text:${JSON.stringify(value)}}`;
  return `${alias}:updateProjectV2ItemFieldValue(input:{${common},value:${v}}){clientMutationId}`;
}

function runMutations(mutations) {
  for (let i = 0; i < mutations.length; i += 20) {
    gql(`mutation{${mutations.slice(i, i + 20).join(" ")}}`);
  }
}

const cell = (s) => String(s).replace(/\|/g, "\\|").replace(/\r?\n/g, " ");

function syncTeam(team, opts, now) {
  const { project: ref } = team;
  console.log(`## ${team.label} → https://github.com/orgs/${ref.owner}/projects/${ref.number}${opts.apply ? "" : " (dry run)"}\n`);
  let project = loadProject(ref);
  console.log(`Project: ${project.title}. You ${project.canUpdate ? "can" : "CANNOT"} edit it.`);
  if (!project.canUpdate) process.exit(1);

  const missingFields = FIELDS.filter((f) => !project.fields.has(f.name));
  if (missingFields.length) {
    console.log(
      `\nFields to create (${missingFields.length}): ${missingFields.map((f) => `${f.name} (${f.type.toLowerCase().replace("_", "-")})`).join(", ")}`,
    );
  }
  if (opts.apply && missingFields.length) {
    if (!opts["create-fields"]) throw new Error("Fields are missing. Re-run with --create-fields to create them.");
    for (const f of missingFields) {
      const args = ["project", "field-create", String(ref.number), "--owner", ref.owner, "--name", f.name, "--data-type", f.type];
      if (f.options) args.push("--single-select-options", f.options.join(","));
      gh(args);
      console.log(`Created field: ${f.name}`);
    }
    project = loadProject(ref);
  }

  const rows = loadTeamRows(team, now);
  const boardItems = loadItems(ref);
  const byKey = new Map(boardItems.map((i) => [`${i.content.repository.nameWithOwner}#${i.content.number}`, i]));
  const rowKeys = new Set(rows.map((r) => `${r.repo}#${r.number}`));

  const plan = [];
  const notOnBoard = [];
  const problems = [];
  for (const r of rows) {
    const item = byKey.get(`${r.repo}#${r.number}`);
    if (!item && !opts["add-missing"]) {
      notOnBoard.push(r);
      continue;
    }
    const changes = [];
    FIELDS.forEach((f, i) => {
      const want = f.value(r, team);
      const have = item ? currentValue(item[`f${i}`]) : null;
      if (same(want, have)) return;
      const live = project.fields.get(f.name);
      if (live?.options && want != null && !live.options.some((o) => o.name === want)) {
        problems.push(`${r.repo}#${r.number}: "${want}" is not an option of ${f.name}`);
        return;
      }
      changes.push({ field: f, want, have });
    });
    plan.push({ row: r, item, changes });
  }

  const adding = plan.filter((p) => !p.item);
  const updating = plan.filter((p) => p.item && p.changes.length);
  const unchanged = plan.filter((p) => p.item && !p.changes.length).length;
  console.log(
    `\nOpen PRs: ${rows.length}. Update: ${updating.length}. Add to board: ${adding.length}. Already up to date: ${unchanged}. Not on board and skipped: ${notOnBoard.length}.`,
  );

  if (updating.length || adding.length) {
    console.log("\n| PR | Waiting On | Fields changing |");
    console.log("| --- | --- | --- |");
    for (const p of [...adding, ...updating]) {
      const wo = p.changes.find((c) => c.field.name === "Waiting On");
      const detail = opts.verbose
        ? p.changes.map((c) => `${c.field.name}: ${c.have ?? "—"} → ${c.want ?? "—"}`).join("; ")
        : `${p.changes.length}`;
      const pr = `[${p.row.repo.split("/")[1]}#${p.row.number}](${p.row.url})${p.item ? "" : " (add)"}`;
      console.log(`| ${[pr, wo ? `${wo.have ?? "—"} → ${wo.want}` : p.row.waitingOn, detail].map(cell).join(" | ")} |`);
    }
  }
  if (notOnBoard.length) {
    console.log(
      `\nOpen PRs not on the board (use --add-missing to add them): ${notOnBoard.map((r) => `${r.repo.split("/")[1]}#${r.number}`).join(", ")}`,
    );
  }
  const outside = boardItems.filter(
    (i) => i.content.state === "OPEN" && !rowKeys.has(`${i.content.repository.nameWithOwner}#${i.content.number}`),
  );
  if (outside.length) {
    console.log(
      `\nOpen on the board but outside this team's repos (left alone): ${outside.map((i) => `${i.content.repository.nameWithOwner.split("/")[1]}#${i.content.number}`).join(", ")}`,
    );
  }
  if (problems.length) console.log(`\nProblems (skipped):\n${problems.map((p) => `- ${p}`).join("\n")}`);

  if (!opts.apply) {
    console.log("\nDry run only. Nothing was changed. Add --apply to write (--create-fields if fields are missing).");
    return;
  }

  const mutations = [];
  let n = 0;
  for (const p of plan) {
    let itemId = p.item?.id;
    if (!itemId) {
      const res = gql(`mutation{addProjectV2ItemById(input:{projectId:"${project.id}",contentId:"${p.row.nodeId}"}){item{id}}}`);
      itemId = res.data.addProjectV2ItemById.item.id;
    }
    for (const c of p.changes) mutations.push(fieldMutation(`m${n++}`, project.id, itemId, project.fields.get(c.field.name), c.want));
  }
  runMutations(mutations);
  console.log(`\nApplied: ${adding.length} PRs added, ${mutations.length} field values written.`);
}

const opts = parseArgs(process.argv.slice(2), {
  team: "list",
  config: "value",
  apply: "flag",
  "create-fields": "flag",
  "add-missing": "flag",
  verbose: "flag",
  now: "value",
});
const now = opts.now ? new Date(opts.now) : new Date();
if (opts.team.length === 0) throw new Error("Pass --team <name> (a team with a project in the config)");
for (const team of selectTeams(loadConfig({ configPath: opts.config }), opts.team)) {
  if (!team.project) throw new Error(`Team "${team.name}" has no "project" in the config`);
  syncTeam(team, opts, now);
}
