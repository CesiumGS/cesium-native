/**
 * Shared data loading for the table CLI and the board sync: fetch a team's
 * open PRs through the GraphQL API (via the `gh` CLI) and classify them.
 */
import { execFileSync } from "node:child_process";
import { classify, DEFAULT_IGNORED_LOGINS, normalizePr } from "./state.mjs";

const QUERY = `
query($owner:String!,$name:String!,$cursor:String){
  repository(owner:$owner,name:$name){
    pullRequests(states:OPEN,first:20,after:$cursor,orderBy:{field:CREATED_AT,direction:DESC}){
      pageInfo{hasNextPage endCursor}
      nodes{
        id number title url isDraft createdAt additions deletions mergeable authorAssociation
        author{login __typename}
        reviewRequests(first:10){nodes{requestedReviewer{__typename ... on User{login} ... on Team{slug}}}}
        latestOpinionatedReviews(first:20){nodes{state submittedAt author{login __typename}}}
        reviewThreads(first:50){nodes{isResolved
          first:comments(first:1){nodes{createdAt author{login __typename}}}
          last:comments(last:1){nodes{createdAt author{login __typename}}}}}
        commits(last:1){nodes{commit{statusCheckRollup{state contexts(first:50){nodes{
          __typename ... on CheckRun{name conclusion} ... on StatusContext{context state}}}}}}}
        timelineItems(last:80,itemTypes:[PULL_REQUEST_COMMIT,HEAD_REF_FORCE_PUSHED_EVENT,ISSUE_COMMENT,PULL_REQUEST_REVIEW,READY_FOR_REVIEW_EVENT]){nodes{
          __typename
          ... on PullRequestCommit{commit{committedDate author{user{login __typename}}}}
          ... on HeadRefForcePushedEvent{createdAt actor{login __typename}}
          ... on IssueComment{createdAt author{login __typename}}
          ... on PullRequestReview{submittedAt state author{login __typename}}
          ... on ReadyForReviewEvent{createdAt actor{login __typename}}
        }}
      }
    }
  }
}`;

function gql(vars) {
  const args = ["api", "graphql", "-f", `query=${QUERY}`];
  for (const [k, v] of Object.entries(vars)) if (v != null) args.push("-f", `${k}=${v}`);
  return JSON.parse(execFileSync("gh", args, { encoding: "utf8", maxBuffer: 64 * 1024 * 1024 }));
}

function fetchOpenPrs(repo) {
  const [owner, name] = repo.split("/");
  const nodes = [];
  let cursor = null;
  do {
    const { data } = gql({ owner, name, cursor });
    const page = data.repository.pullRequests;
    nodes.push(...page.nodes);
    cursor = page.pageInfo.hasNextPage ? page.pageInfo.endCursor : null;
  } while (cursor);
  return nodes;
}

/**
 * Open PRs for a team with their classified state, longest-waiting first
 * within each state.
 * @param {{repos: string[], ignoredLogins: string[]}} team A team from loadConfig.
 */
export function loadTeamRows(team, now = new Date()) {
  const ignored = [...DEFAULT_IGNORED_LOGINS, ...team.ignoredLogins];
  const rows = [];
  for (const repo of team.repos) {
    for (const node of fetchOpenPrs(repo)) {
      const pr = normalizePr(node, repo, ignored);
      rows.push({ ...pr, ...classify(pr, now) });
    }
  }
  return rows.sort((a, b) => a.waitingOn.localeCompare(b.waitingOn) || b.waitingDays - a.waitingDays);
}
