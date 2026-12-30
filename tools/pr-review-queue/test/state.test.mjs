import assert from "node:assert/strict";
import { test } from "node:test";
import { ciLabel, classify, normalizePr, WAITING_ON_STATES } from "../src/state.mjs";

const NOW = new Date("2026-12-18T12:00:00Z");
const human = (login) => ({ login, __typename: "User" });
const bot = { login: "copilot-pull-request-reviewer", __typename: "Bot" };

function node(over = {}) {
  return {
    number: 1,
    title: "t",
    url: "u",
    isDraft: false,
    createdAt: "2026-12-01T12:00:00Z",
    additions: 10,
    deletions: 5,
    mergeable: "MERGEABLE",
    authorAssociation: "MEMBER",
    author: human("alice"),
    reviewRequests: { nodes: [] },
    latestOpinionatedReviews: { nodes: [] },
    reviewThreads: { nodes: [] },
    commits: { nodes: [{ commit: { statusCheckRollup: { state: "SUCCESS", contexts: { nodes: [] } } } }] },
    timelineItems: { nodes: [] },
    ...over,
  };
}
const commit = (at) => ({ __typename: "PullRequestCommit", commit: { committedDate: at, author: { user: human("alice") } } });
const comment = (at, who) => ({ __typename: "IssueComment", createdAt: at, author: who });
const review = (at, state, who) => ({ __typename: "PullRequestReview", submittedAt: at, state, author: who });
const approvedBy = (who, at = "2026-12-09T12:00:00Z") => ({ nodes: [{ state: "APPROVED", submittedAt: at, author: human(who) }] });

// Every state must also be an option on the project's Waiting On field.
function run(n) {
  const r = classify(normalizePr(n, "o/r"), NOW);
  assert.ok(WAITING_ON_STATES.includes(r.waitingOn), `${r.waitingOn} is missing from WAITING_ON_STATES`);
  return r;
}

test("no reviews and no reviewer assigned needs a reviewer", () => {
  const r = run(node({ timelineItems: { nodes: [commit("2026-12-10T12:00:00Z")] } }));
  assert.equal(r.waitingOn, "Needs reviewer");
  assert.equal(r.since, "2026-12-01T12:00:00Z");
});

test("requested reviewer means waiting on first review from them", () => {
  const r = run(node({ reviewRequests: { nodes: [{ requestedReviewer: { login: "bob" } }] } }));
  assert.equal(r.waitingOn, "Reviewer: first review");
  assert.equal(r.nextOwner, "bob");
});

test("Copilot review and comments are ignored for activity and state", () => {
  const r = run(
    node({
      timelineItems: {
        nodes: [commit("2026-12-05T12:00:00Z"), review("2026-12-17T12:00:00Z", "COMMENTED", bot), comment("2026-12-17T13:00:00Z", bot)],
      },
    }),
  );
  assert.equal(r.waitingOn, "Needs reviewer");
  assert.equal(r.lastActivity.at, "2026-12-05T12:00:00Z");
});

test("changes requested stays with author until they push, then returns to reviewer", () => {
  const cr = { nodes: [{ state: "CHANGES_REQUESTED", submittedAt: "2026-12-08T12:00:00Z", author: human("bob") }] };
  const requested = review("2026-12-08T12:00:00Z", "CHANGES_REQUESTED", human("bob"));
  const waiting = run(node({ latestOpinionatedReviews: cr, timelineItems: { nodes: [commit("2026-12-02T12:00:00Z"), requested] } }));
  assert.equal(waiting.waitingOn, "Author: changes requested");
  const pushed = run(node({ latestOpinionatedReviews: cr, timelineItems: { nodes: [requested, commit("2026-12-12T12:00:00Z")] } }));
  assert.equal(pushed.waitingOn, "Reviewer: re-review");
  assert.equal(pushed.nextOwner, "bob");
  assert.equal(pushed.since, "2026-12-12T12:00:00Z");
});

test("approved with no unresolved human threads is ready to merge", () => {
  assert.equal(run(node({ latestOpinionatedReviews: approvedBy("bob") })).waitingOn, "Ready to merge");
});

test("unresolved human thread blocks merge; bot-started threads are not counted", () => {
  const thread = (who) => ({
    isResolved: false,
    first: { nodes: [{ createdAt: "2026-12-09T11:00:00Z", author: who }] },
    last: { nodes: [{ createdAt: "2026-12-09T11:00:00Z", author: who }] },
  });
  const approved = approvedBy("bob");
  assert.equal(run(node({ latestOpinionatedReviews: approved, reviewThreads: { nodes: [thread(human("bob"))] } })).waitingOn, "Author: address comments");
  assert.equal(run(node({ latestOpinionatedReviews: approved, reviewThreads: { nodes: [thread(bot)] } })).waitingOn, "Ready to merge");
});

test("reviewer comment after author activity waits on author; author reply waits on reviewer", () => {
  const a = run(node({ timelineItems: { nodes: [commit("2026-12-02T12:00:00Z"), comment("2026-12-10T12:00:00Z", human("bob"))] } }));
  assert.equal(a.waitingOn, "Author: respond to feedback");
  const b = run(node({ timelineItems: { nodes: [comment("2026-12-10T12:00:00Z", human("bob")), comment("2026-12-11T12:00:00Z", human("alice"))] } }));
  assert.equal(b.waitingOn, "Reviewer: re-review");
  assert.equal(b.nextOwner, "bob");
});

test("CLA check matches the word, not Clang; failing CI and conflicts go to author", () => {
  const ctx = (name) => ({
    commits: { nodes: [{ commit: { statusCheckRollup: { state: "FAILURE", contexts: { nodes: [{ name, conclusion: "FAILURE" }] } } } }] },
  });
  assert.equal(run(node(ctx("Ubuntu - Clang Debug"))).waitingOn, "Author: CI failing");
  assert.equal(run(node(ctx("check-cla"))).waitingOn, "Author: CLA check failing");
  assert.equal(run(node({ mergeable: "CONFLICTING" })).waitingOn, "Author: merge conflicts");
});

test("CI label distinguishes no checks from repos that do not build on PRs", () => {
  const claOnly = {
    commits: { nodes: [{ commit: { statusCheckRollup: { state: "SUCCESS", contexts: { nodes: [{ name: "check-cla", conclusion: "SUCCESS" }] } } } }] },
  };
  const none = { commits: { nodes: [{ commit: { statusCheckRollup: null } }] } };
  const pr = (n) => normalizePr(node(n), "o/unreal");
  assert.equal(ciLabel(pr(claOnly), ["o/unreal"]), "no PR CI");
  assert.equal(ciLabel(pr(claOnly), []), "success");
  assert.equal(ciLabel(pr(none), []), "no checks");
});

test("extra ignored logins are treated as bots", () => {
  const ci = human("ci-helper");
  const n = node({ timelineItems: { nodes: [commit("2026-12-05T12:00:00Z"), comment("2026-12-17T12:00:00Z", ci)] } });
  assert.equal(classify(normalizePr(n, "o/r", ["ci-helper"]), NOW).waitingOn, "Needs reviewer");
  assert.equal(classify(normalizePr(n, "o/r", []), NOW).waitingOn, "Author: respond to feedback");
});

test("drafts are their own state and days waiting are calendar days", () => {
  // Fri 2026-12-11 12:00 to Fri 2026-12-18 12:00 spans a weekend: 7 calendar days.
  const r = run(node({ isDraft: true, timelineItems: { nodes: [commit("2026-12-11T12:00:00Z")] } }));
  assert.equal(r.waitingOn, "Draft");
  assert.equal(r.waitingDays, 7);
});
