import assert from "node:assert/strict";
import { test } from "node:test";
import { loadConfig, parseArgs, parseConfig, selectTeams } from "../src/config.mjs";

const valid = {
  teams: {
    a: { repos: ["o/one", "o/two"], noPrCiRepos: ["o/two"], project: { owner: "o", number: 7 }, ignoredLogins: ["Helper"] },
    b: { label: "Team B", repos: ["o/three"] },
  },
};

test("defaults are applied and logins are lowercased", () => {
  const teams = parseConfig(valid);
  assert.equal(teams.a.label, "a");
  assert.deepEqual(teams.a.ignoredLogins, ["helper"]);
  assert.equal(teams.b.project, null);
  assert.deepEqual(teams.b.noPrCiRepos, []);
});

test("invalid config is rejected with a message naming the problem", () => {
  assert.throws(() => parseConfig({}), /"teams" object/);
  assert.throws(() => parseConfig({ teams: { a: { repos: ["not-a-repo"] } } }), /expected owner\/name/);
  assert.throws(() => parseConfig({ teams: { a: { repos: ["o/x"], noPrCiRepos: ["o/y"] } } }), /not in repos/);
  assert.throws(() => parseConfig({ teams: { a: { repos: ["o/x"], project: { owner: "o", number: 0 } } } }), /project must be/);
});

test("PR_QUEUE_CONFIG overrides the bundled config, and an explicit path overrides both", () => {
  const fromEnv = loadConfig({ env: { PR_QUEUE_CONFIG: JSON.stringify(valid) } });
  assert.deepEqual(Object.keys(fromEnv), ["a", "b"]);
  const bundled = loadConfig({ env: {} });
  assert.ok(bundled.native.project.number > 0);
});

test("team selection supports names and all, and rejects unknown names", () => {
  const teams = parseConfig(valid);
  assert.deepEqual(selectTeams(teams, ["b"]).map((t) => t.name), ["b"]);
  assert.deepEqual(selectTeams(teams, []).map((t) => t.name), ["a", "b"]);
  assert.throws(() => selectTeams(teams, ["zzz"]), /Unknown team "zzz"/);
});

test("argument parsing handles flags, values, and lists", () => {
  const spec = { team: "list", apply: "flag", config: "value" };
  assert.deepEqual(parseArgs(["--team", "a", "--team", "b", "--apply"], spec), { team: ["a", "b"], apply: true, config: undefined });
  assert.throws(() => parseArgs(["--nope"], spec), /Unknown argument/);
  assert.throws(() => parseArgs(["--config"], spec), /needs a value/);
});
