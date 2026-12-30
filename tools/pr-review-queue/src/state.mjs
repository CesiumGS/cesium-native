/**
 * Pure PR review-state logic: GraphQL node -> normalized model -> "waiting on" state.
 * No I/O here so it can be unit tested with fixtures.
 */

export const DEFAULT_IGNORED_LOGINS = [
  "copilot",
  "copilot-pull-request-reviewer",
  "copilot-swe-agent",
  "github-actions",
  "dependabot",
  "claassistant",
];

const DAY_MS = 86400000;

/**
 * Every value `classify` can return as `waitingOn`. The project's
 * single-select options must mirror this list.
 */
export const WAITING_ON_STATES = [
  "Draft",
  "Author: CLA check failing",
  "Author: merge conflicts",
  "Author: changes requested",
  "Reviewer: re-review",
  "Author: CI failing",
  "Author: address comments",
  "Ready to merge",
  "Author: respond to feedback",
  "Reviewer: first review",
  "Needs reviewer",
];

/**
 * @param {{login?: string, __typename?: string} | null | undefined} actor
 * @param {string[]} ignored Lowercase logins that never count as people.
 */
export function isBotActor(actor, ignored = DEFAULT_IGNORED_LOGINS) {
  if (!actor || !actor.login) return true;
  const login = actor.login.toLowerCase();
  return actor.__typename === "Bot" || login.endsWith("[bot]") || ignored.includes(login);
}

// Whole word only, so "Clang Debug" does not match.
const isClaCheck = (name) => /(^|[^a-z])cla([^a-z]|$)/i.test(name);

/**
 * Human-readable CI column. In repos that do not build on PRs, only a CLA
 * check means there is no real CI.
 */
export function ciLabel(pr, noPrCiRepos = []) {
  if (noPrCiRepos.includes(pr.repo) && pr.nonClaCheckCount === 0) return "no PR CI";
  return pr.ci === "NONE" ? "no checks" : pr.ci.toLowerCase();
}

const REVIEW_STATE_LABEL = {
  APPROVED: "approved",
  CHANGES_REQUESTED: "changes requested",
  COMMENTED: "review comment",
  DISMISSED: "dismissed",
};

/**
 * Turns a pullRequests GraphQL node (see QUERY in queue.mjs) into the model
 * `classify` uses.
 */
export function normalizePr(node, repo, ignored = DEFAULT_IGNORED_LOGINS) {
  const author = node.author?.login ?? "ghost";
  const authorIsBot = isBotActor(node.author, ignored);
  const events = [];
  const add = (kind, at, actor, label) => {
    if (!at || isBotActor(actor, ignored)) return;
    events.push({ kind, at, actor: actor.login, side: actor.login === author ? "author" : "other", label });
  };

  let readyAt = node.createdAt;
  for (const t of node.timelineItems.nodes) {
    switch (t.__typename) {
      case "PullRequestCommit":
        // Commits are attributed to the PR author side; only bot-authored commits are dropped.
        if (!isBotActor(t.commit.author?.user ?? { login: author }, ignored)) {
          events.push({ kind: "push", at: t.commit.committedDate, actor: author, side: "author", label: "pushed" });
        }
        break;
      case "HeadRefForcePushedEvent":
        add("push", t.createdAt, t.actor, "force-pushed");
        break;
      case "IssueComment":
        add("comment", t.createdAt, t.author, "comment");
        break;
      case "PullRequestReview":
        if (t.state !== "PENDING") add("review", t.submittedAt, t.author, REVIEW_STATE_LABEL[t.state] ?? t.state.toLowerCase());
        break;
      case "ReadyForReviewEvent":
        readyAt = t.createdAt;
        add("ready", t.createdAt, t.actor, "marked ready");
        break;
    }
  }

  let unresolvedThreads = 0;
  for (const th of node.reviewThreads.nodes) {
    const first = th.first.nodes[0];
    const last = th.last.nodes[0];
    if (last) add("thread", last.createdAt, last.author, "thread reply");
    // Threads started by Copilot or other bots are noise for the "unresolved" count.
    if (!th.isResolved && first && !isBotActor(first.author, ignored)) unresolvedThreads++;
  }

  const humanReviews = node.latestOpinionatedReviews.nodes.filter(
    (r) => !isBotActor(r.author, ignored) && r.author.login !== author,
  );
  const rollup = node.commits.nodes[0]?.commit.statusCheckRollup;
  const checks = (rollup?.contexts.nodes ?? []).map((c) => ({
    name: c.name ?? c.context,
    failed: ["FAILURE", "TIMED_OUT", "STARTUP_FAILURE", "ERROR"].includes(c.conclusion ?? c.state),
  }));

  return {
    repo,
    nodeId: node.id,
    number: node.number,
    title: node.title,
    url: node.url,
    author,
    authorIsBot,
    authorType: ["OWNER", "MEMBER"].includes(node.authorAssociation) ? "Team" : "Community",
    isDraft: node.isDraft,
    createdAt: node.createdAt,
    readyAt,
    mergeable: node.mergeable,
    ci: rollup ? rollup.state : "NONE",
    nonClaCheckCount: checks.filter((c) => !isClaCheck(c.name)).length,
    claFailing: checks.some((c) => isClaCheck(c.name) && c.failed),
    size: node.additions + node.deletions,
    requestedReviewers: node.reviewRequests.nodes
      .map((r) => r.requestedReviewer?.login ?? r.requestedReviewer?.slug)
      .filter(Boolean),
    changesRequestedAt: maxAt(humanReviews.filter((r) => r.state === "CHANGES_REQUESTED").map((r) => r.submittedAt)),
    changesRequestedBy: humanReviews.filter((r) => r.state === "CHANGES_REQUESTED").map((r) => r.author.login),
    approvedAt: maxAt(humanReviews.filter((r) => r.state === "APPROVED").map((r) => r.submittedAt)),
    unresolvedThreads,
    events,
  };
}

function maxAt(list) {
  return list.length ? list.reduce((a, b) => (Date.parse(b) > Date.parse(a) ? b : a)) : null;
}

function latest(events) {
  return events.reduce((a, b) => (!a || Date.parse(b.at) > Date.parse(a.at) ? b : a), null);
}

export function workingDaysBetween(fromIso, now) {
  let days = 0;
  const end = now.getTime();
  for (let t = Date.parse(fromIso); t + DAY_MS <= end; t += DAY_MS) {
    const dow = new Date(t).getUTCDay();
    if (dow !== 0 && dow !== 6) days++;
  }
  return days;
}

/**
 * Returns the first matching state. `since` is when the PR entered that state
 * where an event marks it; otherwise it falls back to the last human activity
 * (flagged by `approx: true`).
 */
export function classify(pr, now = new Date()) {
  const lastAny = latest(pr.events);
  const lastAuthor = latest(pr.events.filter((e) => e.side === "author"));
  const feedback = pr.events.filter((e) => e.side === "other" && ["comment", "review", "thread"].includes(e.kind));
  const lastFeedback = latest(feedback);
  const fallback = lastAny?.at ?? pr.createdAt;
  const reviewers = [...new Set([...feedback.map((e) => e.actor), ...pr.requestedReviewers])];

  const author = (waitingOn, since, extra = {}) => ({ waitingOn, since, nextOwner: pr.author, ...extra });
  const reviewer = (waitingOn, since, owners = reviewers) => ({ waitingOn, since, nextOwner: owners.join(", ") || "—" });
  const afterAuthor = (t) => lastAuthor && Date.parse(lastAuthor.at) > Date.parse(t);

  let result;
  if (pr.isDraft) result = author("Draft", fallback);
  else if (pr.claFailing) result = author("Author: CLA check failing", fallback, { approx: true });
  else if (pr.mergeable === "CONFLICTING") result = author("Author: merge conflicts", fallback, { approx: true });
  else if (pr.changesRequestedAt) {
    result = afterAuthor(pr.changesRequestedAt)
      ? reviewer("Reviewer: re-review", lastAuthor.at, pr.changesRequestedBy)
      : author("Author: changes requested", pr.changesRequestedAt);
  } else if (["FAILURE", "ERROR"].includes(pr.ci)) result = author("Author: CI failing", fallback, { approx: true });
  else if (pr.approvedAt) {
    result =
      pr.unresolvedThreads > 0
        ? author("Author: address comments", lastFeedback?.at ?? pr.approvedAt)
        : author("Ready to merge", pr.approvedAt);
  } else if (lastFeedback) {
    result =
      Date.parse(lastFeedback.at) > Date.parse(lastAuthor?.at ?? 0)
        ? author("Author: respond to feedback", lastFeedback.at)
        : reviewer("Reviewer: re-review", lastAuthor.at, [...new Set(feedback.map((e) => e.actor))]);
  } else if (pr.requestedReviewers.length) {
    result = reviewer("Reviewer: first review", pr.readyAt, pr.requestedReviewers);
  } else result = { waitingOn: "Needs reviewer", since: pr.readyAt, nextOwner: "—" };

  return {
    ...result,
    lastActivity: lastAny
      ? { at: lastAny.at, label: `${lastAny.label}${lastAny.side === "other" ? ` (${lastAny.actor})` : ""}` }
      : null,
    waitingDays: Math.floor((now - Date.parse(result.since)) / DAY_MS),
    waitingWorkingDays: workingDaysBetween(result.since, now),
  };
}
