# PR Review Queue

Shows what each open pull request is waiting on (the author, a reviewer, or a merge), since when, and the last human activity. It can print that as a markdown table and sync it into custom fields on a GitHub Project so a team can sort and filter on it.

The tool is self-contained: it has no dependencies beyond Node.js 20 or later and the [GitHub CLI](https://cli.github.com/), and nothing outside this directory knows about specific repositories. Which repos and project it covers comes entirely from [config.json](config.json), so it can be moved to another repository or pointed at another team without code changes.

## Usage

```bash
cd tools/pr-review-queue
npm run queue -- --team native          # markdown table of open PRs
npm run queue -- --team native --json   # same data as JSON
npm run sync -- --team native           # dry run: show what would change in the project
npm run sync -- --team native --apply   # write to the project
npm test
```

`gh` must be authenticated. Reading needs access to the configured repos. Syncing needs write access to the configured project.

Sync options:

| Option | Effect |
| --- | --- |
| `--apply` | Write changes. Without it nothing is changed. |
| `--create-fields` | With `--apply`, create any missing fields. Needed on the first run against a project. |
| `--add-missing` | Also add open PRs that are not on the project yet. They get an empty Status. |
| `--verbose` | List each field change instead of a count. |
| `--config <file>` | Use a different config file. |

## What each PR is waiting on

The first matching rule wins. Days Waiting counts from the point in the last column, which is also the Waiting Since date.

| Waiting on | Rule | Clock starts at |
| --- | --- | --- |
| Draft | The PR is a draft. | Last human activity |
| Author: CLA check failing | A check whose name contains the word `cla` failed. | Last human activity (approximate) |
| Author: merge conflicts | GitHub reports the PR as conflicting. | Last human activity (approximate) |
| Author: changes requested | A person requested changes and the author has not pushed or replied since. | The changes request |
| Reviewer: re-review | Changes were requested, or feedback was given, and the author has since pushed or replied. | The author's last push or reply |
| Author: CI failing | Checks rolled up to failure or error. | Last human activity (approximate) |
| Author: address comments | Approved, but a review thread started by a person is unresolved. | The last feedback, or the approval |
| Ready to merge | A person approved and nothing is blocking. | The approval |
| Author: respond to feedback | Someone other than the author commented or reviewed after the author's last activity. | The last feedback |
| Reviewer: first review | No feedback yet and a reviewer is requested. | When the PR was opened or marked ready for review |
| Needs reviewer | No feedback yet and no reviewer is requested. | When the PR was opened or marked ready for review |

Notes on the values:

- Bots (`Bot` accounts, logins ending in `[bot]`, Copilot, github-actions, dependabot, CLAassistant, plus `ignoredLogins` from the config) never count as activity, feedback, or unresolved threads. GitHub's own `updatedAt` is not used because bots and label changes bump it.
- Last human activity is the latest push, force-push, comment, review, thread reply, or ready-for-review by a person.
- Days Waiting is whole calendar days (complete 24-hour periods, weekends and holidays included) since the PR entered its state. A `~` in the table means the start is approximated from last human activity, because no event marks it (conflicts, failing CI, CLA).
- Days Waiting and Last Human Activity often differ. Activity that does not change the state, such as the author commenting while waiting for a first review, updates Last Human Activity but does not reset Days Waiting.
- Dates are in UTC, so evening activity in the Americas can show the next day's date.
- Pushes are dated by commit date plus force-push events, so a rebased long-lived branch can look older than it is.
- Commits are attributed to the PR author. A maintainer pushing to someone else's branch counts as author activity.
- CI shows `no PR CI` for repos listed in `noPrCiRepos` that do not build on pull requests and only have a CLA check, and `no checks` when GitHub has no check results for the latest commit (for example, PRs with merge conflicts). Neither counts as failing.
- Bot-authored PRs are classified like any other; the next owner shows the bot, not the person who assigned it.
- Only the latest 80 timeline events and 50 review threads per PR are read.

## Project fields

The sync writes these fields and nothing else; it never touches Status or any other existing field.

| Field | Type |
| --- | --- |
| Waiting On | Single select, one option per state above |
| Days Waiting | Number |
| Waiting Since | Date |
| Last Human Activity | Date |
| Last Activity | Text |
| Next Owner | Text |
| CI | Single select: success, failure, pending, no checks, no PR CI |
| Lines Changed | Number |
| Unresolved Threads | Number |

Things to know about the project:

- Only open PRs in the configured repos are updated. Closed and merged PRs keep their last values.
- Re-running is idempotent: only changed values are written. Days Waiting changes daily.
- The single-select options must match the states in `WAITING_ON_STATES` (`src/state.mjs`). If a state is added or renamed, update the field options in the project too. The sync reports any value that is not an option and skips it.
- GitHub hides newly created fields in existing views. Show them in a view's field settings, or with the `updateProjectV2View` GraphQL mutation and `visibleFieldIds`.

## Configuration

`config.json` has one entry per team:

```json
{
  "teams": {
    "native": {
      "label": "Native Runtimes",
      "repos": ["CesiumGS/cesium-native", "CesiumGS/cesium-unreal", "CesiumGS/cesium-unity"],
      "noPrCiRepos": ["CesiumGS/cesium-unreal", "CesiumGS/cesium-unity"],
      "project": { "owner": "CesiumGS", "number": 68 },
      "ignoredLogins": []
    }
  }
}
```

- `repos` is required. `project`, `noPrCiRepos`, `ignoredLogins`, and `label` are optional. A team needs a `project` only to use `sync`.
- The config is chosen by `--config <file>`, then the `PR_QUEUE_CONFIG` environment variable (the JSON itself), then `config.json`. The environment variable lets a workflow in another repository supply its own config without a file.
- The config is validated on load, and errors name the field that is wrong.

## Scheduled run

[.github/workflows/pr-review-queue.yml](../../.github/workflows/pr-review-queue.yml) runs the sync on weekdays at set US Eastern times (`timezone: "America/New_York"`, so daylight saving is handled) and can be started by hand (a dry run unless "apply" is checked). Each cron entry covers the days that share a time; add an entry with its own `timezone` to run at another time.

It needs a repository secret named `PR_REVIEW_QUEUE_TOKEN` with write access to the project. The built-in `GITHUB_TOKEN` cannot write to organization projects. A classic personal access token with only the `project` scope, or a GitHub App, should work when the configured repositories are public, because reading public data needs no extra access. This has not been verified end to end from a workflow run. Use a token that has no access to private repositories, because anyone with write access to this repository can change the workflow.

## Reusing it elsewhere

To run it for another team, copy this directory, change `config.json`, and add a workflow like the one above. Because the config can come from an environment variable, a workflow in a different repository can also check out this directory and set `PR_QUEUE_CONFIG`. If you do that from a private repository, pin the checkout to a commit rather than a branch, since the job will run with that repository's token.
