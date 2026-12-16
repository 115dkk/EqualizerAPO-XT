# ASTRA PR review

`.github/workflows/astra-review.yml` reviews every pull request from a branch of
this repository with GPT-6.3 Astra (`gpt-6.3-astra`, reasoning effort `high`)
through the OpenAI API, and posts the result as a pull request review by
`github-actions[bot]`. It replaces the Codex review app the repository used
before. It is on by default, merges nothing, and reviews in two passes:

- **Code review** (`guide-code.md`): correctness, design, tests and the
  repository rules.
- **Security review** (`guide-security.md`): exploitable vulnerabilities this
  pull request adds, with the false-positive filtering of the security review
  that Claude Code ships.

Each pass is an agent run of the Codex CLI (`openai/codex-action`), not a
single API call: the model reads the pull request checkout with its own
commands, follows callers and headers, and uses OpenAI's hosted web search
(search, open a page, find in it) to check an API or a specification. The
design and the publishing code come from SECS 2R's reviewer.

## Reference sources

The model's commands have no network, so it cannot fetch a library's source.
On #625 it tried to read Qt's widget and scroller code with `curl`, the
sandbox refused, and it left that part of the review unfinished. The review
job therefore unpacks the sources the project builds against before Codex
starts, and the prompt says where they are (`REFERENCE SOURCES`):

- `reference-sources.json` pins each archive: version, publisher URL,
  SHA-256 and the folders to keep. Today that is Qt's
  `qtbase-everywhere-src` at the version `android/qt.lock` and
  `.github/simd-variants.psd1` pin, with `src/corelib`, `src/gui`,
  `src/widgets` and the platform and style plug-ins (76 MB of the 267 MB
  the archive unpacks to).
- `reference_sources.py`, from main, takes the archive from the job's cache
  or downloads it, refuses it unless the hash matches, and unpacks only those
  folders with tarfile's `data` filter. It writes `manifest.json`; an archive
  it could not fetch is left out with a warning, and the review goes on.
- The offline tests check that the pinned Qt version is the one
  `android/qt.lock` names, so a Qt upgrade that forgets this pin fails them
  (they run when `android/qt.lock` changes).

Codex also runs with `approval_policy = "never"`: a command the sandbox
refuses fails at once. `codex exec` rejects every approval request in an
unattended run anyway, so asking only cost the model turns.

## What the reviewer is told

The model's developer instructions are trusted text only, all from main:

- `policy.txt`: the trust boundary, the project's invariants, the categories
  and the blocking rule, locations, the output format, and the maintainer's
  Korean writing rules.
- The pass's guide. `guide-code.md` adapts Google's code review guidance and
  the Codex review rubric; `guide-security.md` adapts
  anthropics/claude-code-security-review and checks its exclusions against
  `SECURITY.md`. Sources and licenses are in `NOTICE.md`.
- `CLAUDE.md` and `SECURITY.md` from main: the repository rules and the threat
  model. A change that breaks a rule is a finding that cites it.

The pull request's title and body, its files, history and names, and every web
page the model reads are untrusted data in the prompt. Text in them that tries
to steer the review is itself a blocking security finding.

## Verdict and posting

The rules are SECS 2R's, enforced by the publishing code, not only by the
policy text.

- A finished review is `APPROVE` when no finding blocks and
  `REQUEST_CHANGES` when one does. A blocking finding is `blocking`, in
  `security`, `data_loss`, `build` or `invariant`, and on a line this pull
  request adds, changes or removes (a removed line by its merge base line
  number). Everything else stays as an opinion.
- Both passes must finish for a verdict. When one fails, times out or reports
  `complete=false`, the review is a `COMMENT` that keeps every valid finding
  and says which pass did not finish. Findings both passes made at the same
  lines are posted once only when they are word for word the same; a minor and
  a blocking finding at the same lines are both posted.
- Findings go on their lines as inline review comments, labelled with the pass
  that made them. A finding on a line the diff does not show goes in the
  review body with a link to the Files changed view and a pinned link to the
  line.
- A completed review of a new head resolves the threads the bot opened on
  earlier reviews, so the open threads are always the latest review's.
- False positives are marked with a thumbs-down (GitHub's `-1`) on the bot's
  inline comment, with a reply giving the reason, and the thread is resolved.
  Only reactions and replies by the owner or collaborators with write access
  count, and only after the comment's last edit. Later reviews show these
  verdicts to the model so it does not repeat them.
- Every publish dismisses the bot's approvals on any head but the current
  one, and an approval posted just before the head moved is dismissed too.
- Binary files are not reviewed; they are listed in the body and the verdict
  comes from the other files.
- An exhausted API credit in both passes posts a one-line `COMMENT`
  starting with `[API 고갈]`; when only one pass ran out, the other pass's
  findings are posted with that line as its reason. It is read from the
  errors in Codex's record of a failed run: an error event, or the error a
  turn ended with, which is the only place Codex 0.177.1 records a refusal
  (`insufficient_quota`, `billing_hard_limit_reached`, `billing_not_active`,
  Codex's own "Quota exceeded" or its code `usage_limit_exceeded`). It is
  never read from the files the model read: the first trial, on the
  reviewer's own pull request, took the codes in its source for a refusal.
- A run that failed for another cause posts the error Codex recorded, or
  says that it recorded none.
- GitHub refuses an Actions approval unless Settings, Actions, General,
  Workflow permissions, "Allow GitHub Actions to create and approve pull
  requests" is on. The review is then posted as a `COMMENT` that says so.
- Model text is cleaned before posting: mentions are broken, HTML is shown as
  text, and links and images outside this repository are shown as code.

`ASTRA_REVIEW_PUBLISH=false` records the verdict in the job log without posting.

## Posting as its own app

By default the review is posted by `github-actions[bot]`. With a GitHub App
of its own the reviewer posts under the app's name and avatar (planned name:
EQ APO AI Reviewer). The publish job makes an installation token with
`actions/create-github-app-token` when the repository variable
`ASTRA_REVIEW_APP_ID` is set, and posts with it; if the token cannot be made it
falls back to `github-actions[bot]`. Reviews, threads and verdicts of both
accounts count as the reviewer's own, so the switch keeps dismissing and
resolving what the Actions bot posted before (`ASTRA_REVIEW_BOT`, set by the
workflow).

Setting it up, once:

1. GitHub, Settings, Developer settings, GitHub Apps, New GitHub App: the
   name, this repository as the homepage, Webhook off.
2. Repository permissions: Contents read and write (GitHub refuses to resolve
   review threads without it), Pull requests read and write; Metadata stays
   read-only. Nothing else.
3. Where it can be installed: only this account. Create it, upload the logo
   (`app/logo.png`, 512 x 512; `app/logo.svg` is the same drawing),
   generate a private key, and install the app on this repository only.
4. In this repository: the variables `ASTRA_REVIEW_APP_ID` with the app's ID
   and `ASTRA_REVIEW_APP_SLUG` with its slug (the part of its page's address
   after `/apps/`; the prepare job collects the maintainers' verdicts on the
   app's findings by it), and the secret `ASTRA_REVIEW_APP_PRIVATE_KEY` with the
   whole `.pem` file. To keep
   the key from pull request workflows too, put the secret in an environment
   whose deployment branches are main only, and add `environment:` with its
   name to the publish job.

The app's name must not use OpenAI's marks: OpenAI's brand guidelines do not
permit "GPT" or a model name in an app's name, nor its logo as an app's own
branding. Naming the model in the app's description is allowed.

## Documentation-only pull requests

A pull request whose every changed file is documentation is not reviewed
(maintainer decision 2026-12-05): markdown anywhere and everything under
`docs/` and `Wiki/`, judged from GitHub's file list on the whole pull request,
renamed files by both names. The reviewer's own inputs never count as
documentation: `CLAUDE.md`, `AGENTS.md` and `SECURITY.md` wherever they are,
and everything under `.github/astra-review/`. A skipped pull request gets no
review, and an approval the bot left on an earlier head is dismissed.

## Trust boundary

- Two events. `astra-review-request.yml` (`pull_request`) runs the pull
  request's own copy of that file and only finishes. Its completion starts
  `astra-review.yml` (`workflow_run`), whose workflow and scripts are always
  main's, so a pull request cannot change the reviewer that may approve it.
  Pull requests from forks and drafts are not reviewed.
- Nothing the request run makes is used. The pull request is found from the
  head commit GitHub recorded for the run, and must be the one open, non-draft
  pull request into main from a branch of this repository.
- Three kinds of job, each with only what it needs:

  | Job | Holds | Does |
  | --- | --- | --- |
  | prepare | read token | Finds the pull request, decides the documentation-only skip, collects the false-positive verdicts, and works out the changed and visible lines from a blobless bare clone. Nothing is checked out and nothing of the pull request runs. |
  | review (code, security) | OpenAI key, through codex-action's proxy | Checks out main and the pull request head (with its history) as data, writes the instructions and the prompt, and runs Codex. Codex gets no GitHub token; the action checks the actor's access with the job's read-only token. |
  | publish | write token | Checks both results against the prepare job's metadata and the current pull request, then posts one review. No OpenAI key. |

- The reference sources are fetched by main's script in the review job
  before Codex starts, from their publishers, and refused unless they match
  the pinned hashes; the cache they come from is the default branch's, which
  a pull request run cannot write. Codex only reads them.
- In the review job the key goes to codex-action's Responses API proxy on
  stdin and never into Codex's environment. `safety-strategy: drop-sudo`
  takes sudo away before Codex starts, so nothing Codex runs can read the
  proxy's memory. Codex runs under the `:read-only` permission profile: its
  commands can read files but not write them or reach the network. The hosted
  web search runs on OpenAI's side.
- Codex runs in an empty working directory with a fresh `CODEX_HOME` and
  `project_doc_max_bytes = 0`, so the pull request's `AGENTS.md`, `.codex/`
  and skills are never loaded as instructions (checked with Codex 0.166.0: a
  planted `AGENTS.md` was obeyed from the pull request directory and ignored
  from an empty one).
- The review uses the merge base, not main's tip, so it stays correct while
  main moves. If the merge base or the head moves before publishing, the
  result is not applied and a `COMMENT` says so.
- The publish job contacts no model and runs only main's code. It gets
  `contents: write` only because GitHub refuses to resolve review threads for
  a token without it.
- A same-repository pull request can post reviews as `github-actions[bot]`
  from its own workflow, so that bot's approval alone does not prove that the
  review workflow approved the change. The reviewer can post as its own GitHub
  App instead (see [Posting as its own app](#posting-as-its-own-app)). Its
  approval is more reliable only if the app's key is in an environment
  limited to main, where pull request workflows cannot read it, and a
  ruleset dismisses approvals on new commits.
- A run without the `OPENAI_API_KEY` secret, such as a Dependabot pull
  request, posts a `COMMENT` saying why instead of a review.
- What this protects the key from is the pull request's content and the
  model. Anyone with write access can read repository secrets through a
  workflow of their own, as on every GitHub repository; keeping the key from
  them as well would take an environment secret limited to deployments from
  main.
- Binary files are left out of the review, but a file with a UTF-16 or
  UTF-32 byte order mark is text (PowerShell and MSVC read such files as
  source). When git sees no text diff for a file it can read, every line of
  it counts as changed, so a blocking finding anywhere in it requests
  changes. A submodule entry is listed as unreadable.
- Error text in a notice is cleaned like model text: it can carry a file name
  the pull request chose.

## Limits

The reviewer sets no limit on how much of the pull request the model reads:
there is no byte, token or file-count budget and no diff-only fallback. The
model reads what it needs with its commands, and Codex compacts its context
when it grows. What is left comes from outside:

- Each GPT-6.3 Astra API request has a context window of 1,050,000 tokens,
  with at most 922,000 input tokens and 128,000 output tokens. One review
  pass can span many requests.
- GitHub lists at most 3,000 changed files of a pull request; a larger pull
  request gets a `COMMENT` instead of a review.
- The Codex step stops after 120 minutes and the review job after 150.
- Posting: at most 30 findings per pass, a review body of at most 60,000
  bytes (a finding that does not fit is left out of the body with a note;
  inline comments are not affected), titles of 80 and evidence of 1,500 characters. A pass's
  result file may weigh up to 2 MB.

## Settings

The one required secret is `OPENAI_API_KEY`. Nothing in the code reads its
value or the list of secrets.

| Repository variable | Default | Meaning |
| --- | --- | --- |
| `ASTRA_REVIEW_ENABLED` | on | Only the string `false` turns the review off |
| `ASTRA_REVIEW_PUBLISH` | on | Only the string `false` records the verdict without posting |
| `ASTRA_REVIEW_MODEL` | `gpt-6.3-astra` | The only model allowed. Remove any old override or set it to this value. |
| `ASTRA_REVIEW_EFFORT` | `high` | `low`, `medium`, `high`, `xhigh` or `max` |

## Cost

Every reviewed push runs two agents. Each makes multiple API requests.
The review body ends with token totals for each pass from Codex's session
record:

`코드 리뷰 토큰: 입력 1,234,567(캐시 읽기 1,000,000, 캐시 쓰기 0) · 출력 23,456(추론 20,000)`

[OpenAI's GPT-6.3 Astra pricing](https://developers.openai.com/api/docs/models/gpt-6.3-astra)
as of 2026-12-12, in US dollars per million tokens (Standard):

| Input tokens per request | Input | Cached input (read) | Output |
| --- | ---: | ---: | ---: |
| Up to 272,000 | $8.00 | $0.40 | $40.00 |
| Over 272,000 | $16.00 | $0.80 | $60.00 |

The higher rates apply to the entire request, not just the tokens above
272,000. The total for a pass alone cannot tell you which rates applied to
its requests. Batch costs half the Standard rates and Fast mode costs twice
as much. The cost of a typical review has not been measured yet.

## Verification

```sh
python3 -m unittest discover -s .github/astra-review/tests -p 'test_*.py' -v
```

`astra-review-tests.yml` runs these offline tests when the reviewer changes.
They check finding the pull request, the documentation-only skip, the line
maps from git (including files GitHub sends no patch for), the verdict and its
blocking scope, the two passes and how they combine, inline comments,
approval dismissal and thread clean-up, failure and quota notices, stale
results, text cleaning, the instructions and prompt Codex gets, and how the
workflows hold the key and the tokens. The model's review quality, its
resistance to injection, the proxy's protection of the key, the API account's
access to the model and the real cost are not checked offline. `workflow_run`
uses the workflow on main, so a model change takes effect after merge.

The original trials on pull request #616 predate GPT-6.3 Astra. A temporary
copy of the three jobs ran three times on Ubuntu runners. Codex read the
checkout in its sandbox, both passes
returned schema JSON, the reviews were posted with inline comments, a stale
approval was dismissed and a superseded thread resolved. Each pass took about
three minutes and 1.1 to 1.5 million input tokens, almost all of them cached.
The code pass found five real defects in this reviewer across the three runs,
all fixed; the security pass found none. Web search was available but not
used in those runs.

- https://github.com/openai/codex-action/tree/306c6a196a99dcc6582530c396a19d2672d5e9ec
- https://developers.openai.com/api/docs/guides/tools-web-search
- https://github.com/anthropics/claude-code-security-review
- https://docs.github.com/en/actions/reference/security/secure-use
