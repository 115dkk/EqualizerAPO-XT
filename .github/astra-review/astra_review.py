"""Prepare and publish the ASTRA review of a pull request (.github/astra-review/README.md).

prepare runs with read access only. It finds the pull request, decides whether
it changes documentation only, collects the maintainers' false-positive
verdicts and works out from git which lines changed, without checking out or
executing anything of the pull request. publish runs with write access and no
OpenAI key: it checks the two passes' results against that metadata and posts
one review. The model runs in between (codex_review.py), with the key and
without a GitHub token.
"""
import argparse
from datetime import datetime
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import subprocess
import time
import urllib.error
import urllib.request
from urllib.parse import quote


def strict_json(raw):
    """json.loads that refuses duplicate keys and NaN or Infinity."""
    def pairs(items):
        result = {}
        for key, value in items:
            if key in result:
                raise ValueError("Duplicate JSON key")
            result[key] = value
        return result

    def invalid_constant(value):
        raise ValueError("Non-finite JSON constant")

    return json.loads(raw, object_pairs_hook=pairs, parse_constant=invalid_constant)


def _header(headers, name):
    return headers.get(name) if headers is not None else None


def _retry_delay(error, attempt, headers=None):
    headers = error.headers if headers is None else headers
    reset = _header(headers, "x-ratelimit-reset")
    # GitHub sends the reset time of the hourly window with nearly every
    # answer, so it decides the wait only when the window is spent; a 5xx with
    # requests left is retried like any other.
    if reset is not None and _header(headers, "x-ratelimit-remaining") == "0":
        try:
            remaining = float(reset) - time.time()
        except (TypeError, ValueError):
            remaining = 0
        if remaining > 120:
            raise error
        if remaining > 0:
            return remaining + 1
    retry_after = _header(headers, "Retry-After")
    if retry_after is not None:
        try:
            return min(60.0, max(0.0, float(retry_after)))
        except (TypeError, ValueError):
            pass
    return float(2 ** attempt)


MAX_RESULT_BYTES = 60_000
# What one pass's result may weigh. It is not the review body's limit above:
# thirty findings with Korean evidence of 1,500 characters pass the policy and
# weigh far more than a body, and inline comments are posted apart from it.
MAX_MODEL_RESULT_BYTES = 2_000_000
# The metadata carries the changed and visible line ranges of every changed
# file; there is no limit on how much of the pull request the model reads.
MAX_METADATA_BYTES = 50_000_000
MAX_API_RESPONSE_BYTES = 10_000_000
# GitHub lists at most 3,000 files of a pull request, 100 per page. This is
# the one input limit left, and it is GitHub's.
MAX_LISTED_FILES = 3_000
# The false-positive verdicts (thumbs-down on a finding) cost at most this
# many more requests: comment pages of this PR and of the repository, one
# reaction list and one re-read per checked finding, one permission check per
# reactor who is not the owner.
MAX_FEEDBACK_PAGES = 3
MAX_FEEDBACK_REACTIONS = 40
MAX_PERMISSION_CHECKS = 10
MAX_FALSE_POSITIVES = 30
SHA = re.compile(r"[0-9a-f]{40}")
HUNK = re.compile(r"@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@")
# Only these may request changes, and only on a line the PR adds, changes or
# removes (maintainer decision, kept 2026-11-03); every other finding is an
# opinion in an approving review, so a speculative or out-of-scope concern
# never blocks.
RC_CATEGORIES = ("security", "data_loss", "build", "invariant")
CATEGORIES = RC_CATEGORIES + ("behavior", "other")
QUOTA_NOTICE = ("[API 고갈] OpenAI API 크레딧이 바닥나 이번 커밋은 리뷰하지 못했습니다. "
                "크레딧을 충전한 뒤 이 워크플로를 다시 실행하면 리뷰합니다.")
APPROVAL_REFUSED = ("\n\n저장소 설정에서 GitHub Actions의 PR 승인이 꺼져 있어 Approval 대신 이 댓글로 남깁니다. "
                    "Settings → Actions → General의 'Allow GitHub Actions to create and approve pull requests'를 켜면 Approval로 게시합니다.")
RETRY_CODES = {429, 500, 502, 503, 504}
# The two passes over the same pull request (codex_review.py), each with its
# own guide, and how the review names them.
PASSES = (("code", "코드 리뷰"), ("security", "보안 리뷰"))
PASS_FAILURE_STAGES = ("codex", "quota")
TITLE_TAG = re.compile(r"\[P[0-3]\]")
# A pull request whose every changed file is documentation is not reviewed
# (maintainer decision 2026-12-05). The reviewer's own inputs never count as
# documentation: CLAUDE.md, AGENTS.md and SECURITY.md are its rules wherever
# they sit, and .github/astra-review/ is the reviewer.
DOC_DIRECTORIES = ("docs/", "Wiki/")
REVIEWER_INPUT_NAMES = ("CLAUDE.md", "AGENTS.md", "SECURITY.md")
REVIEWER_DIRECTORY = ".github/astra-review/"
# git without a terminal, a user config or a system config: nothing of the
# runner's or the pull request's settings applies to the reads below.
GIT_ENV = {
    "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
    "HOME": os.environ.get("RUNNER_TEMP", "/tmp"),
    "GIT_TERMINAL_PROMPT": "0",
    "GIT_CONFIG_NOSYSTEM": "1",
    "GIT_CONFIG_GLOBAL": os.devnull,
    "LC_ALL": "C",
} | {
    # What the network needs: a proxy where one is set, and on Windows the
    # system folders without which name resolution fails.
    name: os.environ[name] for name in ("HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy",
                                        "NO_PROXY", "no_proxy", "SYSTEMROOT", "WINDIR", "TEMP", "TMP")
    if name in os.environ
}
GIT_TIMEOUT_SECONDS = 1800


class NoPullRequest(ValueError):
    """The workflow head does not identify exactly one reviewable pull request."""


def require(ok, message):
    if not ok:
        raise ValueError(message)


def code(text):
    """Return text as an inline code span fenced past any backtick run."""
    text = str(text)
    fence = "`" * (max((len(run) for run in re.findall(r"`+", text)), default=0) + 1)
    pad = " " if text.startswith("`") or text.endswith("`") else ""
    return f"{fence}{pad}{text}{pad}{fence}"


def _retryable(error):
    if error.code in RETRY_CODES:
        return True
    return (error.code == 403
            and (_header(error.headers, "x-ratelimit-remaining") == "0"
                 or _header(error.headers, "Retry-After") is not None))


def api(path, data=None, method=None, accept=None, sleeper=time.sleep):
    """Call a repository or GraphQL endpoint, retrying reads but never writes."""
    require(path.startswith("/repos/") or path == "/graphql", "Repository API only")
    verb = method or ("POST" if data is not None else "GET")
    graphql_query = path == "/graphql" and isinstance(data, dict) and isinstance(data.get("query"), str)
    graphql_mutation = graphql_query and data["query"].lstrip().startswith("mutation")
    retry = verb == "GET" or (graphql_query and not graphql_mutation)
    headers = {
        "Authorization": "Bearer " + os.environ["GH_TOKEN"],
        "Accept": accept or "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28",
    }
    if data is not None:
        headers["Content-Type"] = "application/json"
    body = None if data is None else json.dumps(data).encode()
    for attempt in range(4):
        request = urllib.request.Request(
            "https://api.github.com" + path, data=body, headers=headers, method=verb,
        )
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                raw = response.read(MAX_API_RESPONSE_BYTES + 1)
            require(len(raw) <= MAX_API_RESPONSE_BYTES, "API response exceeds byte budget")
            return strict_json(raw)
        except urllib.error.HTTPError as error:
            if not retry or attempt == 3 or not _retryable(error):
                raise
            sleeper(_retry_delay(error, attempt))
        # A dropped connection is raised from reading the response, not as
        # URLError (RemoteDisconnected is both an HTTPException and a ConnectionError).
        except (urllib.error.URLError, TimeoutError, http.client.HTTPException, ConnectionError):
            if not retry or attempt == 3:
                raise
            sleeper(float(2 ** attempt))
    raise AssertionError("unreachable")


def trigger(event):
    run = event["workflow_run"]
    repository = event["repository"]["full_name"]
    require(run["event"] == "pull_request", "Workflow run did not come from a pull request")
    require(run["conclusion"] == "success", "Review request workflow did not succeed")
    require(run["head_repository"]["full_name"] == repository, "Fork workflow runs are not reviewed")
    require(isinstance(run.get("head_sha"), str) and SHA.fullmatch(run["head_sha"]), "Invalid head SHA")
    return repository, run["head_sha"]


def _same_repository(side, repository):
    return isinstance(side, dict) and isinstance(side.get("repo"), dict) and side["repo"].get("full_name") == repository


def _candidate(pr, repository, head_sha):
    return (isinstance(pr, dict) and pr.get("state") == "open" and pr.get("draft") is False
            and isinstance(pr.get("base"), dict) and pr["base"].get("ref") == "main"
            and _same_repository(pr["base"], repository)
            and isinstance(pr.get("head"), dict) and _same_repository(pr["head"], repository)
            and pr["head"].get("sha") == head_sha and type(pr.get("number")) is int)


def find_pr(repository, head_sha, request=api):
    """The one open pull request of this repository into main whose head is
    head_sha. The triggering run's own pull_requests field is not used: it is
    empty for forks and sometimes for branches of this repository, and the
    head commit GitHub recorded for the run is all this workflow takes from it."""
    pulls = request(f"/repos/{repository}/commits/{head_sha}/pulls?per_page=100")
    matches = [pr for pr in pulls if _candidate(pr, repository, head_sha)] if isinstance(pulls, list) else []
    if len(matches) != 1:
        raise NoPullRequest(f"no unique open pull request for {head_sha}")
    return request(f"/repos/{repository}/pulls/{matches[0]['number']}")


def merge_base(repository, base_sha, head_sha, request=api):
    value = request(f"/repos/{repository}/compare/{base_sha}...{head_sha}?per_page=1")
    sha = value.get("merge_base_commit", {}).get("sha") if isinstance(value, dict) else None
    require(isinstance(sha, str) and SHA.fullmatch(sha), "Invalid merge base SHA")
    return sha


def identity(event, request=api):
    repository, head_sha = trigger(event)
    pr = find_pr(repository, head_sha, request)
    require(_candidate(pr, repository, head_sha), "Pull request is no longer reviewable")
    base_sha = pr.get("base", {}).get("sha")
    require(isinstance(base_sha, str) and SHA.fullmatch(base_sha), "Invalid base SHA")
    return ({"repository": repository, "pr": pr["number"], "head_sha": head_sha,
             "merge_base_sha": merge_base(repository, base_sha, head_sha, request)}, pr)


def text_lines(text):
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    return lines


def _add_range(ranges, number):
    if ranges and ranges[-1][1] == number - 1:
        ranges[-1][1] = number
    else:
        ranges.append([number, number])


def patch_info(patch):
    """Return additions, deletions, changed lines, diff lines and side maxima."""
    result = {
        "additions": 0, "deletions": 0,
        "changed": {"head": [], "base": []},
        "diff": {"head": [], "base": []},
        "limits": {"head": 0, "base": 0},
    }
    if not isinstance(patch, str):
        return result
    old = new = 0
    active = False
    for line in text_lines(patch):
        match = HUNK.match(line)
        if match:
            old, new = int(match.group(1)), int(match.group(2))
            active = True
            continue
        if not active or line.startswith("\\"):
            continue
        if line.startswith("+"):
            result["additions"] += 1
            _add_range(result["changed"]["head"], new)
            _add_range(result["diff"]["head"], new)
            result["limits"]["head"] = max(result["limits"]["head"], new)
            new += 1
        elif line.startswith("-"):
            result["deletions"] += 1
            _add_range(result["changed"]["base"], old)
            _add_range(result["diff"]["base"], old)
            result["limits"]["base"] = max(result["limits"]["base"], old)
            old += 1
        else:
            _add_range(result["diff"]["head"], new)
            _add_range(result["diff"]["base"], old)
            result["limits"]["head"] = max(result["limits"]["head"], new)
            result["limits"]["base"] = max(result["limits"]["base"], old)
            old += 1
            new += 1
    return result


def changed_ranges(patch, side="head"):
    return patch_info(patch)["changed"][side]


def _file_list(repository, pr, request):
    changed_files = pr.get("changed_files")
    require(type(changed_files) is int and 0 < changed_files <= MAX_LISTED_FILES,
            "PR is empty or lists more files than GitHub returns")
    root = f"/repos/{repository}/pulls/{pr['number']}"
    files = []
    page = 1
    while len(files) < changed_files:
        batch = request(root + f"/files?per_page=100&page={page}")
        require(isinstance(batch, list), "Invalid file list")
        if not batch:
            break
        files.extend(batch)
        page += 1
    require(len(files) == changed_files, "Incomplete file list")
    require(all(isinstance(item, dict) and isinstance(item.get("filename"), str) for item in files),
            "Invalid file list")
    return files


def _feedback_pages(path, request):
    comments = []
    separator = "&" if "?" in path else "?"
    for page in range(1, MAX_FEEDBACK_PAGES + 1):
        batch = request(path + f"{separator}per_page=100&page={page}")
        require(isinstance(batch, list), "Invalid review comment list")
        comments.extend(batch)
        if len(batch) < 100:
            break
    return comments


def _feedback_comment(value):
    try:
        require(isinstance(value, dict), "Invalid review comment")
        require(type(value.get("id")) is int, "Invalid review comment ID")
        reply_to = value.get("in_reply_to_id")
        require(reply_to is None or type(reply_to) is int, "Invalid review comment parent")
        user = value.get("user")
        require(isinstance(user, dict), "Invalid review comment user")
        require(isinstance(user.get("login"), str) and isinstance(user.get("type"), str),
                "Invalid review comment user")
        require(isinstance(value.get("author_association"), str), "Invalid review comment association")
        for key in ("path", "body", "pull_request_url", "created_at", "updated_at"):
            require(isinstance(value.get(key), str), f"Invalid review comment {key}")
        reactions = value.get("reactions")
        require(isinstance(reactions, dict) and type(reactions.get("-1")) is int,
                "Invalid review comment reactions")
        return value
    except (KeyError, TypeError, ValueError):
        return None


def _thumbs_down_reactors(repository, comment_id, request):
    reactions = request(
        f"/repos/{repository}/pulls/comments/{comment_id}/reactions?content=-1&per_page=100"
    )
    require(isinstance(reactions, list), "Invalid reaction list")
    reacted = {}
    for reaction in reactions:
        try:
            require(isinstance(reaction, dict) and isinstance(reaction.get("user"), dict),
                    "Invalid reaction")
            login = reaction["user"].get("login")
            require(isinstance(login, str), "Invalid reaction user")
            when = _timestamp(reaction.get("created_at"))
            if login not in reacted or when < reacted[login]:
                reacted[login] = when
        except (KeyError, TypeError, ValueError):
            continue
    return reacted


def _timestamp(value):
    require(isinstance(value, str), "Invalid timestamp")
    return datetime.fromisoformat(value.replace("Z", "+00:00"))


def _trusted_reactor(repository, login, request, cache):
    if login in cache:
        return cache[login]
    owner = repository.split("/", 1)[0]
    if login == owner:
        cache[login] = True
        return True
    # Past the budget a reactor counts as untrusted; anyone can react.
    if sum(1 for checked in cache if checked != owner) >= MAX_PERMISSION_CHECKS:
        return False
    try:
        value = request(
            f"/repos/{repository}/collaborators/{quote(login, safe='')}/permission"
        )
        require(isinstance(value, dict) and isinstance(value.get("permission"), str),
                "Invalid collaborator permission")
        trusted = value["permission"] in ("admin", "maintain", "write")
    except Exception:
        trusted = False
    cache[login] = trusted
    return trusted
CLAUDE_FOOTERS = ("_🤖 Addressed by [Claude Code](https://claude.com/claude-code)_",
                  "_Generated by [Claude Code](https://claude.ai/code)_")


def _without_claude_footer(text):
    """A reply without the attribution footer the maintainers' agent adds,
    and the rule above it."""
    lines = text.splitlines()
    if not lines or lines[-1].strip() not in CLAUDE_FOOTERS:
        return text
    lines.pop()
    while lines and lines[-1].strip() == "":
        lines.pop()
    if lines and lines[-1].strip() == "---":
        lines.pop()
        while lines and lines[-1].strip() == "":
            lines.pop()
    return "\n".join(lines)


def _feedback_pull_number(repository, url):
    prefix = f"https://api.github.com/repos/{repository}/pulls/"
    require(url.startswith(prefix), "Invalid review comment pull request URL")
    number = url[len(prefix):]
    require(number.isdecimal() and int(number) > 0, "Invalid review comment pull request URL")
    return int(number)


def false_positives(repository, pr_number, request=api):
    root = f"/repos/{repository}/pulls"
    current = _feedback_pages(f"{root}/{pr_number}/comments", request)
    recent = _feedback_pages(f"{root}/comments?sort=created&direction=desc", request)
    comments = {}
    for value in current + recent:
        comment = _feedback_comment(value)
        if comment is not None:
            comments.setdefault(comment["id"], comment)

    findings = [comment for comment in comments.values()
                if comment.get("in_reply_to_id") is None
                and comment["user"]["login"] in bot_logins()
                and comment["body"].startswith("**[P")
                and comment["reactions"]["-1"] >= 1]
    findings.sort(key=lambda comment: comment["created_at"], reverse=True)
    replies = {}
    for comment in comments.values():
        parent = comment.get("in_reply_to_id")
        if parent is not None:
            replies.setdefault(parent, []).append(comment)
    for values in replies.values():
        values.sort(key=lambda comment: comment["created_at"])

    permission_cache = {}
    verdicts = []
    for finding in findings[:MAX_FEEDBACK_REACTIONS]:
        reactors = _thumbs_down_reactors(repository, finding["id"], request)
        # A same-repository PR workflow can edit a github-actions[bot] comment,
        # and a thumbs-down judged the text it saw. So the comment is read
        # again after its reactions and must be the version listed, and only
        # a reaction strictly after that version's last edit counts: GitHub's
        # timestamps have whole seconds, and an edit in the reaction's second
        # may have come after it.
        again = _feedback_comment(request(f"/repos/{repository}/pulls/comments/{finding['id']}"))
        if (again is None or again["body"] != finding["body"]
                or again["updated_at"] != finding["updated_at"]):
            continue
        try:
            edited = _timestamp(finding["updated_at"])
        except ValueError:
            continue
        trusted = {login for login, reacted in reactors.items()
                   if reacted > edited
                   and _trusted_reactor(repository, login, request, permission_cache)}
        if not trusted:
            continue
        reasons = [_without_claude_footer(reply["body"])
                   for reply in replies.get(finding["id"], [])
                   if reply["user"]["login"] in trusted]
        try:
            verdicts.append({
                "pull_request": _feedback_pull_number(repository, finding["pull_request_url"]),
                "path": finding["path"],
                "finding": _cut(finding["body"], 1500),
                "reason": _cut("\n\n".join(reasons), 1500),
            })
        except (KeyError, TypeError, ValueError):
            continue
        if len(verdicts) == MAX_FALSE_POSITIVES:
            break
    return verdicts


def is_doc_path(path):
    """Whether a changed file is documentation for the docs-only skip:
    markdown anywhere and everything under docs/ and Wiki/, except the
    reviewer's own inputs."""
    if path.rsplit("/", 1)[-1] in REVIEWER_INPUT_NAMES or path.startswith(REVIEWER_DIRECTORY):
        return False
    return path.lower().endswith(".md") or path.startswith(DOC_DIRECTORIES)


def docs_only(files):
    """Whether every changed file, under its old name too, is documentation."""
    return bool(files) and all(
        is_doc_path(item["filename"])
        and (not isinstance(item.get("previous_filename"), str) or is_doc_path(item["previous_filename"]))
        for item in files)


class Git:
    """A blobless bare clone of this repository, read with git's plumbing.

    Nothing is checked out and nothing of the pull request runs: a bare
    repository has no work tree to run a hook, filter or LFS smudge in, the
    diffs pass --no-ext-diff and --no-textconv, and no config is read but the
    clone's own. Blobs come on demand from GitHub, so the clone holds only
    what the review compares."""

    def __init__(self, path, runner=subprocess.run):
        self.path = Path(path)
        self.runner = runner

    @staticmethod
    def _check(result, what):
        if result.returncode != 0:
            detail = result.stderr.decode("utf-8", errors="replace").strip().replace("\n", " ")
            raise ValueError(f"git {what} failed: {detail[:300]}")
        return result.stdout

    def run(self, *args, data=None):
        result = self.runner(["git", "-C", str(self.path), *args], input=data, capture_output=True,
                             check=False, env=GIT_ENV, timeout=GIT_TIMEOUT_SECONDS)
        return self._check(result, args[0])

    @classmethod
    def clone(cls, repository, head_sha, merge_base_sha, path, runner=subprocess.run):
        result = runner(["git", "clone", "--bare", "--filter=blob:none", "--no-tags", "--quiet",
                         f"https://github.com/{repository}.git", str(path)],
                        capture_output=True, check=False, env=GIT_ENV, timeout=GIT_TIMEOUT_SECONDS)
        cls._check(result, "clone")
        git = cls(path, runner)
        # The head may already be off its branch (a force push); GitHub serves
        # a commit of this repository by its SHA.
        git.run("fetch", "--quiet", "--no-tags", "--filter=blob:none", "origin", head_sha, merge_base_sha)
        return git

    def prefetch(self, merge_base_sha, head_sha):
        """Fetch the blobs of both sides of every changed file in one batch:
        a diff that needs their contents asks the promisor remote for all of
        them at once instead of one request per blob."""
        self.run("diff", "--no-ext-diff", "--no-textconv", "--numstat", "-M", merge_base_sha, head_sha)

    def empty_blob(self):
        return self.run("hash-object", "-w", "--stdin", data=b"").decode().strip()

    def blobs(self, specs):
        """The contents of each `rev:path` spec, or None where it names no
        blob, read through one cat-file process."""
        if not specs:
            return {}
        out = self.run("cat-file", "--batch", data="".join(spec + "\n" for spec in specs).encode())
        contents = {}
        position = 0
        for spec in specs:
            end = out.index(b"\n", position)
            header = out[position:end].decode("utf-8", errors="replace")
            position = end + 1
            fields = header.split(" ")
            if header.endswith(" missing") or header.endswith(" ambiguous") or len(fields) != 3:
                contents[spec] = None
                continue
            if fields[1] != "blob":
                contents[spec] = NOT_A_BLOB
                position += int(fields[2]) + 1
                continue
            size = int(fields[2])
            contents[spec] = out[position:position + size]
            position += size + 1
        return contents

    def diff(self, old, new):
        """The unified diff between two blobs, with git's default context."""
        return self.run("diff", "--no-ext-diff", "--no-textconv", "--no-color", "-U3", old, new
                        ).decode("utf-8", errors="replace")


# A changed entry that is not a file, such as a submodule's commit. It reads
# as binary, so the file is listed as unreadable and preparation goes on.
NOT_A_BLOB = b"\0"
# Source in UTF-16 or UTF-32 carries NUL bytes but is text when its byte order
# mark says so; PowerShell and MSVC read such files as source.
BYTE_ORDER_MARKS = ((b"\xff\xfe\x00\x00", "utf-32-le"), (b"\x00\x00\xfe\xff", "utf-32-be"),
                    (b"\xff\xfe", "utf-16-le"), (b"\xfe\xff", "utf-16-be"))


def _text(raw):
    """Decoded text for counting lines, or None for a binary file. A file
    that is not UTF-8 is still text; its lines are counted the same way."""
    for mark, encoding in BYTE_ORDER_MARKS:
        if raw.startswith(mark):
            try:
                return raw[len(mark):].decode(encoding)
            except UnicodeDecodeError:
                return None
    if b"\0" in raw:
        return None
    try:
        return raw.decode("utf-8")
    except UnicodeDecodeError:
        return raw.decode("latin-1")


def prepare(event, output, git_path, request=api, clone=Git.clone):
    meta, pr = identity(event, request)
    repository, head_sha, merge_base_sha = meta["repository"], meta["head_sha"], meta["merge_base_sha"]
    files = _file_list(repository, pr, request)
    output.mkdir(parents=True, exist_ok=True)
    for name in ("metadata.json", "review-data.json"):
        (output / name).unlink(missing_ok=True)
    if docs_only(files):
        meta.update({"skip": "docs", "files": [item["filename"] for item in files]})
        (output / "metadata.json").write_text(json.dumps(meta), encoding="utf-8")
        return "docs"
    require(all("\n" not in item["filename"] and "\n" not in (item.get("previous_filename") or "")
                for item in files), "A changed file name holds a line break")
    try:
        verdicts = false_positives(repository, pr["number"], request)
    except Exception as error:
        reason = str(error).replace("\n", " ")[:300]
        print(f"false-positive verdicts unavailable: {reason}")
        verdicts = []

    git = clone(repository, head_sha, merge_base_sha, git_path)
    git.prefetch(merge_base_sha, head_sha)
    sides = {}
    for item in files:
        base_path = item.get("previous_filename") or item["filename"]
        sides[item["filename"]] = {
            "base": None if item.get("status") == "added" else f"{merge_base_sha}:{base_path}",
            "head": None if item.get("status") == "removed" else f"{head_sha}:{item['filename']}",
        }
    contents = git.blobs([spec for pair in sides.values() for spec in pair.values() if spec])
    empty = None
    normalized = []
    unreadable = []
    line_limits = {"head": {}, "base": {}}
    changed = {"head": {}, "base": {}}
    visible = {"head": {}, "base": {}}
    for item in files:
        name = item["filename"]
        copy = {key: item.get(key) for key in ("filename", "previous_filename", "status")}
        normalized.append(copy)
        texts = {}
        raws = {}
        for side, spec in sides[name].items():
            if spec is None:
                continue
            raw = contents.get(spec)
            require(raw is not None, f"git has no blob for {spec.split(':', 1)[1]} on the {side} side")
            raws[side] = raw
            texts[side] = _text(raw)
        # What is reviewed is the file as the pull request leaves it, or as it
        # was for a removed file; a binary base under a text head is reviewed.
        primary = "base" if item.get("status") == "removed" else "head"
        if texts.get(primary) is None:
            unreadable.append({"path": name, "reason": "binary"})
            info = patch_info(None)
        else:
            for side, text in texts.items():
                if text is not None:
                    line_limits[side][name] = len(text_lines(text))
            patch = item.get("patch")
            info = patch_info(patch)
            consistent = (isinstance(patch, str)
                          and type(item.get("additions")) is int and type(item.get("deletions")) is int
                          and info["additions"] == item["additions"] and info["deletions"] == item["deletions"])
            if not consistent:
                # GitHub leaves the patch out of a large diff; git has it all.
                if empty is None and (sides[name]["base"] is None or sides[name]["head"] is None):
                    empty = git.empty_blob()
                info = patch_info(git.diff(sides[name]["base"] or empty, sides[name]["head"] or empty))
                if (not info["additions"] and not info["deletions"]
                        and raws.get("base") != raws.get("head")):
                    # git saw no text diff (UTF-16 source, a binary base), so
                    # nothing says which lines changed: every line may carry a
                    # blocking finding, and an empty range would turn a real
                    # one into an approval.
                    for side, text in texts.items():
                        if text is not None and line_limits[side][name] > 0:
                            info["changed"][side] = [[1, line_limits[side][name]]]
        for side in ("head", "base"):
            changed[side][name] = info["changed"][side]
            visible[side][name] = info["diff"][side]

    latest = request(f"/repos/{repository}/pulls/{pr['number']}")
    require(latest.get("head", {}).get("sha") == head_sha, "PR head changed during preparation")
    unreadable_paths = {item["path"] for item in unreadable}
    meta.update({
        "skip": None,
        "false_positive_count": len(verdicts),
        "files": [item["filename"] for item in files],
        "reviewable": [item["filename"] for item in files if item["filename"] not in unreadable_paths],
        "unreadable_files": unreadable,
        "removed_files": [item["filename"] for item in files if item.get("status") == "removed"],
        "added_files": [item["filename"] for item in files if item.get("status") == "added"],
        # A renamed file's base side lives under its old name at the merge base.
        "previous_names": {item["filename"]: item["previous_filename"] for item in files
                           if isinstance(item.get("previous_filename"), str)},
        "line_limits": line_limits,
        "changed_lines": changed,
        "diff_lines": visible,
    })
    data = {
        "identity": {key: meta[key] for key in ("repository", "pr", "head_sha", "merge_base_sha")},
        "pull_request": {"title": pr.get("title") or "", "body": pr.get("body") or ""},
        "files": normalized,
        "binary_files": [item["path"] for item in unreadable],
        "maintainer_false_positives": verdicts,
    }
    (output / "metadata.json").write_text(json.dumps(meta), encoding="utf-8")
    (output / "review-data.json").write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
    return "review"


def _cut(text, limit):
    return text if len(text) <= limit else text[:limit - 1] + "…"


def _sanitize_plain(text):
    text = text.replace("<", "&lt;")
    return re.sub(r"@(?=[A-Za-z0-9_-])", "@⁠", text)


def sanitize(text, repository):
    """Neutralize mentions, HTML and links outside this repository in model
    text, which is posted as the bot's own words. Code spans and fenced blocks
    are left as they are: GitHub renders neither HTML, links nor mentions in
    them, and `Option<T>` must stay readable."""
    prefix = f"https://github.com/{repository}/"
    placeholders = []

    def hold(value):
        token = f"￰{len(placeholders)}￱"
        placeholders.append(value)
        return token

    text = re.sub(r"(?ms)^(`{3,}|~{3,})[^\n]*\n.*?^\1[ \t]*$", lambda match: hold(match.group(0)), str(text))
    # A backtick escaped with a backslash is a literal character in Markdown,
    # not a code span, so it must not shield a mention or a link.
    text = re.sub(r"(?<![`\\])((?:\\\\)*)(`+)(?!`)(.+?)(?<!`)\2(?!`)",
                  lambda match: match.group(1) + hold(match.group(0)[len(match.group(1)):]), text)
    link = re.compile(r"(!?)\[([^\]\n]*)\]\(([^)\s]+)\)")

    def replace_link(match):
        image, label, url = match.groups()
        safe_label = _sanitize_plain(label)
        if url.startswith(prefix):
            return hold(f"{image}[{safe_label}]({url})")
        if image:
            return hold(code(safe_label))
        return safe_label + " " + hold(code(url))

    text = link.sub(replace_link, text)
    url_pattern = re.compile(r"https?://[^\s<>()`]+")

    def replace_url(match):
        url = match.group(0)
        return url if url.startswith(prefix) else hold(code(url))

    text = url_pattern.sub(replace_url, text)
    text = _sanitize_plain(text)
    for index, value in enumerate(placeholders):
        text = text.replace(f"￰{index}￱", value)
    return text


def _metadata(meta, expected):
    require(isinstance(meta, dict), "Invalid metadata object")
    for key, value in expected.items():
        require(meta.get(key) == value, "Artifact identity mismatch")
    require(isinstance(meta.get("merge_base_sha"), str) and SHA.fullmatch(meta["merge_base_sha"]),
            "Invalid metadata merge base")
    require(meta.get("skip") is None, "Metadata of a skipped review")
    for key in ("files", "reviewable", "removed_files", "added_files"):
        require(isinstance(meta.get(key), list) and all(isinstance(path, str) for path in meta[key]),
                f"Invalid metadata {key}")
    require(len(set(meta["files"])) == len(meta["files"]), "Duplicate metadata files")
    require(all(len(paths) == len(set(paths)) and set(paths).issubset(meta["files"])
                for paths in (meta["reviewable"], meta["removed_files"], meta["added_files"])),
            "Invalid metadata file groups")
    require(set(meta["removed_files"]).isdisjoint(meta["added_files"]), "Invalid added/removed files")
    previous = meta.get("previous_names", {})
    require(isinstance(previous, dict) and all(isinstance(old, str) and new in meta["files"]
                                               for new, old in previous.items()), "Invalid previous names")
    unreadable = meta.get("unreadable_files")
    require(isinstance(unreadable, list)
            and all(isinstance(item, dict) and set(item) == {"path", "reason"}
                    and item["path"] in meta["files"] and item["reason"] == "binary" for item in unreadable),
            "Invalid unreadable files")
    unreadable_paths = [item["path"] for item in unreadable]
    require(len(unreadable_paths) == len(set(unreadable_paths))
            and set(meta["reviewable"]) == set(meta["files"]) - set(unreadable_paths),
            "Invalid reviewable files")
    for key in ("line_limits", "changed_lines", "diff_lines"):
        value = meta.get(key)
        require(isinstance(value, dict) and set(value) == {"head", "base"}
                and all(isinstance(value[side], dict) for side in ("head", "base")), f"Invalid metadata {key}")
    require(all(isinstance(limit, int) and not isinstance(limit, bool) and limit >= 0
                for side in ("head", "base") for limit in meta["line_limits"][side].values()),
            "Invalid line limits")
    for key in ("changed_lines", "diff_lines"):
        require(all(isinstance(ranges, list)
                    and all(isinstance(pair, list) and len(pair) == 2
                            and all(type(number) is int for number in pair)
                            and 1 <= pair[0] <= pair[1] for pair in ranges)
                    for side in ("head", "base") for ranges in meta[key][side].values()),
                f"Invalid metadata {key}")


def _valid_finding(value, meta, repository):
    keys = {"priority", "severity", "category", "path", "side", "line", "end_line", "title", "evidence"}
    if not isinstance(value, dict) or set(value) != keys:
        return None
    path, side = value["path"], value["side"]
    if (type(value["priority"]) is not int or value["priority"] not in (0, 1, 2, 3)
            or value["severity"] not in ("minor", "blocking") or value["category"] not in CATEGORIES
            or path not in meta["reviewable"] or side not in ("head", "base")
            or (side == "head" and path in meta["removed_files"])
            or (side == "base" and path in meta["added_files"])):
        return None
    line, end_line = value["line"], value["end_line"]
    limit = meta["line_limits"][side].get(path)
    if (type(line) is not int or type(end_line) is not int or type(limit) is not int
            or not 1 <= line <= end_line <= limit
            or not isinstance(value["title"], str) or not isinstance(value["evidence"], str)):
        return None
    end_line = min(end_line, line + 10)
    title = value["title"].strip()
    # The false-positive verdicts find the bot's findings by this tag.
    if not TITLE_TAG.match(title):
        title = f"[P{value['priority']}] {title}"
    return value | {
        "end_line": end_line,
        "title": sanitize(_cut(title, 80), repository),
        "evidence": sanitize(_cut(value["evidence"], 1500), repository),
    }


def validate_result(value, meta):
    repository = meta["repository"]
    expected_keys = {"head_sha", "merge_base_sha", "complete", "summary", "findings", "reviewed_files"}
    errors = []
    if not isinstance(value, dict):
        return {"valid": False, "complete": False, "complete_review": False, "summary": "", "findings": [],
                "dropped": 0, "omitted": 0, "dropped_blocking": False, "reason": "Invalid result object"}
    if set(value) != expected_keys:
        errors.append("Invalid result keys")
    if value.get("head_sha") != meta["head_sha"] or value.get("merge_base_sha") != meta["merge_base_sha"]:
        errors.append("Wrong review identity")
    complete = value.get("complete") if type(value.get("complete")) is bool else False
    if type(value.get("complete")) is not bool:
        errors.append("Invalid complete flag")
    summary = value.get("summary")
    if not isinstance(summary, str):
        errors.append("Invalid summary")
        summary = ""
    summary = sanitize(_cut(summary, 2000), repository)
    reviewed = value.get("reviewed_files")
    coverage_ok = isinstance(reviewed, list) and all(isinstance(path, str) for path in reviewed) and len(reviewed) == len(set(reviewed))
    if coverage_ok:
        reviewed_set, reviewable = set(reviewed), set(meta["reviewable"])
        coverage_ok = reviewed_set == reviewable if complete else reviewed_set.issubset(reviewable)
    if not coverage_ok:
        errors.append("Invalid reviewed file coverage")
    raw_findings = value.get("findings")
    if not isinstance(raw_findings, list):
        errors.append("Invalid findings")
        raw_findings = []
    findings = []
    dropped = 0
    dropped_blocking = False
    for raw in raw_findings:
        finding = _valid_finding(raw, meta, repository)
        if finding is None:
            dropped += 1
            dropped_blocking = dropped_blocking or (isinstance(raw, dict) and raw.get("severity") == "blocking")
        else:
            findings.append(finding)
    findings.sort(key=lambda finding: (finding["severity"] != "blocking", finding["priority"]))
    omitted = max(0, len(findings) - 30)
    findings = findings[:30]
    valid = not errors
    return {
        # A review that lost a blocking finding to a bad location is not one to
        # clear the earlier review's threads with.
        "valid": valid, "complete": complete,
        "complete_review": valid and complete and coverage_ok and not dropped_blocking,
        "summary": summary, "findings": findings, "dropped": dropped, "omitted": omitted,
        "dropped_blocking": dropped_blocking,
        "reason": "; ".join(errors),
    }


def blocks(finding, meta):
    return (finding["severity"] == "blocking" and finding["category"] in RC_CATEGORIES
            and any(start <= finding["end_line"] and finding["line"] <= end
                    for start, end in meta["changed_lines"][finding["side"]].get(finding["path"], [])))


def verdict(review, meta):
    if not review["valid"] or not review["complete"] or review["dropped_blocking"]:
        return "COMMENT"
    return "REQUEST_CHANGES" if any(blocks(finding, meta) for finding in review["findings"]) else "APPROVE"


def locations(meta, path, side, line, end_line=None):
    end_line = line if end_line is None else end_line
    letter = "R" if side == "head" else "L"
    sha = meta["head_sha"] if side == "head" else meta["merge_base_sha"]
    repo = f"https://github.com/{meta['repository']}"
    # The diff anchor names the file as the pull request does; the base-side
    # permalink needs the name the file had at the merge base.
    diff = f"{repo}/pull/{meta['pr']}/files#diff-{hashlib.sha256(path.encode()).hexdigest()}{letter}{line}"
    blob_path = meta.get("previous_names", {}).get(path, path) if side == "base" else path
    anchor = f"#L{line}" if end_line == line else f"#L{line}-L{end_line}"
    return diff, f"{repo}/blob/{sha}/{quote(blob_path, safe='/')}{anchor}"


def _inline(finding, meta):
    return any(start <= finding["line"] <= finding["end_line"] <= end
               for start, end in meta["diff_lines"][finding["side"]].get(finding["path"], []))


def _note(finding, meta):
    return " (병합 차단 범위 밖이라 의견으로 남깁니다)" if finding["severity"] == "blocking" and not blocks(finding, meta) else ""


def _label(finding):
    return dict(PASSES).get(finding.get("pass"), "")


def _inline_comment(finding, meta):
    body = (f"**{finding['title']}**{_note(finding, meta)}\n"
            f"{code(finding['severity'])} · {code(finding['category'])} · {_label(finding)}\n\n{finding['evidence']}")
    comment = {"path": finding["path"], "body": body, "line": finding["end_line"],
               "side": "RIGHT" if finding["side"] == "head" else "LEFT"}
    if finding["end_line"] > finding["line"]:
        comment.update({"start_line": finding["line"], "start_side": comment["side"]})
    return comment


def _body_finding(index, finding, meta):
    diff, snippet = locations(meta, finding["path"], finding["side"], finding["line"], finding["end_line"])
    shown = f"{finding['path']}:{finding['line']}" + (f"-{finding['end_line']}" if finding["end_line"] > finding["line"] else "")
    evidence = "\n".join("> " + line for line in finding["evidence"].split("\n"))
    return (f"**{index}. {finding['title']}**{_note(finding, meta)}\n"
            f"{code(finding['severity'])} · {code(finding['category'])} · {_label(finding)} · [{code(shown)}]({diff})\n\n"
            f"{snippet}\n\n{evidence}")


def _marker(head_sha, kind):
    return f"<!-- eapo-astra-v1:{head_sha}:{kind} -->"


USAGE_FIELDS = ("input_tokens", "cached_input_tokens", "cache_write_input_tokens",
                "output_tokens", "reasoning_output_tokens")


def _usage_lines(usages):
    lines = []
    for name, label in PASSES:
        usage = usages.get(name)
        if isinstance(usage, dict) and all(type(usage.get(key)) is int and usage[key] >= 0 for key in USAGE_FIELDS):
            lines.append(f"{label} 토큰: 입력 {usage['input_tokens']:,}(캐시 읽기 {usage['cached_input_tokens']:,}, "
                         f"캐시 쓰기 {usage['cache_write_input_tokens']:,}) · 출력 {usage['output_tokens']:,}"
                         f"(추론 {usage['reasoning_output_tokens']:,})")
    return lines


def _build_body(meta, review, kind, reason, body_findings, extra_note=None, usages=None):
    body = _marker(meta["head_sha"], kind) + f"\n검토 대상: `{meta['head_sha']}` (merge base `{meta['merge_base_sha']}`)"
    if reason == QUOTA_NOTICE:
        return body + "\n\n" + reason
    if review:
        for label, summary in review["summaries"]:
            if summary:
                body += f"\n\n#### {label}\n{summary}"
    unreadable = meta.get("unreadable_files", [])
    if unreadable:
        body += "\n\n읽지 못한 파일(바이너리): " + ", ".join(code(item["path"]) for item in unreadable)
    if reason:
        # Error text can carry names the pull request chose (a file name in a
        # git error), so it is cleaned like model text.
        body += "\n\n### 리뷰 상태 안내\n" + sanitize(reason, meta["repository"])
        body += "\n이는 코드 결함 판정이나 병합 차단 요청이 아닙니다."
    if review:
        if review["dropped"]:
            body += f"\n\n형식이나 위치가 잘못된 지적 {review['dropped']}건을 제외했습니다."
            if review["dropped_blocking"]:
                body += " 그 가운데 막는 지적이 있어 승인하지 않았습니다."
        if review["omitted"]:
            body += f"\n\n지적은 리뷰마다 최대 30건만 게시하므로 {review['omitted']}건을 제외했습니다."
    if extra_note:
        body += "\n\n" + extra_note
    if body_findings:
        body += f"\n\n### 지적사항 ({len(body_findings)})"
        for index, finding in enumerate(body_findings, 1):
            body += "\n\n" + _body_finding(index, finding, meta)
    elif review and review["complete"] and not review["findings"] and not reason:
        body += "\n\n지적사항이 없습니다."
    lines = _usage_lines(usages or {})
    if lines:
        body += "\n\n" + "\n".join(lines)
    return body


def _bounded_body(meta, review, kind, reason, findings, extra_note=None, usages=None):
    kept = list(findings)
    removed = 0
    while True:
        note = extra_note
        if removed:
            count_note = f"본문 크기 제한으로 지적 {removed}건을 싣지 못했습니다."
            note = count_note if note is None else note + "\n\n" + count_note
        body = _build_body(meta, review, kind, reason, kept, note, usages)
        if len(body.encode()) <= MAX_RESULT_BYTES:
            return body, kept, False
        if not kept:
            return (_marker(meta["head_sha"], "oversize")
                    + f"\n검토 대상: `{meta['head_sha']}` (merge base `{meta['merge_base_sha']}`)\n\n"
                    + "리뷰 결과가 게시 크기 한도를 초과해 완료 결과를 적용하지 않았습니다. 수동 검토가 필요합니다.", [], True)
        kept.pop()
        removed += 1


def failure_notice(directory, stages=("prepare",)):
    """The reason a stage left instead of its result. A pass directory has
    the codex and quota stages; the review-data directory has prepare."""
    path = directory / "failure.json"
    if not path.exists():
        return "결과 파일이 없습니다. 실행 중단, 시간 초과 또는 아티팩트 전송 실패로 검토를 완료하지 못했습니다."
    raw = path.read_bytes()
    require(len(raw) <= 4000, "Oversized failure record")
    failure = strict_json(raw)
    require(isinstance(failure, dict) and set(failure) == {"stage", "reason"}
            and failure["stage"] in stages, "Invalid failure record")
    require(isinstance(failure["reason"], str) and len(failure["reason"]) <= 1000, "Invalid failure reason")
    if failure["stage"] == "quota":
        return QUOTA_NOTICE
    return f"{failure['stage']} 단계에서 검토를 완료하지 못했습니다: {failure['reason']}"


def _github_error(error):
    try:
        raw = error.read(4096)
        value = strict_json(raw)
    except (AttributeError, OSError, ValueError):
        return ""
    if not isinstance(value, dict):
        return ""
    selected = {key: value[key] for key in ("message", "errors") if key in value}
    return json.dumps(selected, ensure_ascii=False)[:4096]


def _approval_error(text):
    lowered = text.lower()
    return "github actions" in lowered and "approv" in lowered and any(
        phrase in lowered for phrase in ("not permitted", "may not", "cannot", "not allowed")
    )


def _dismiss(repository, pr_number, review_id, message, request):
    request(f"/repos/{repository}/pulls/{pr_number}/reviews/{review_id}/dismissals",
            {"message": message, "event": "DISMISS"}, method="PUT")


# The account the review is posted as: the reviewer's GitHub App when the
# workflow mints its token (ASTRA_REVIEW_BOT, "<app slug>[bot]"), otherwise the
# Actions bot. Reviews, threads and verdicts of either count as this
# reviewer's own, so after the switch the reviewer still dismisses and
# resolves what the Actions bot posted before.
ACTIONS_BOT = "github-actions[bot]"
BOT_LOGIN = re.compile(r"[a-z0-9](?:[a-z0-9-]{0,98}[a-z0-9])?\[bot\]")


def bot_logins():
    configured = os.environ.get("ASTRA_REVIEW_BOT", "").strip()
    if configured != ACTIONS_BOT and BOT_LOGIN.fullmatch(configured):
        return (configured, ACTIONS_BOT)
    return (ACTIONS_BOT,)


def graphql_bot_logins():
    """GraphQL names a bot author without the [bot] suffix REST gives it."""
    return tuple(login.removesuffix("[bot]") for login in bot_logins())


def _dismiss_stale_approvals(repository, pr_number, current_head, request):
    root = f"/repos/{repository}/pulls/{pr_number}"
    page = 1
    while True:
        reviews = request(root + f"/reviews?per_page=100&page={page}")
        require(isinstance(reviews, list), "Invalid review history")
        for review in reviews:
            if (review.get("user", {}).get("login") in bot_logins()
                    and review.get("state") == "APPROVED" and review.get("commit_id") != current_head
                    and type(review.get("id")) is int):
                try:
                    _dismiss(repository, pr_number, review["id"],
                             "최신 커밋과 다른 커밋에 남은 승인을 해제합니다.", request)
                except Exception as error:
                    print(f"stale approval dismissal failed: {type(error).__name__}: {str(error)[:300]}")
        if len(reviews) < 100:
            return
        page += 1
        require(page <= 100, "Review history too large")
THREADS_QUERY = """query ReviewThreads($owner: String!, $name: String!, $number: Int!, $after: String) {
  repository(owner: $owner, name: $name) {
    pullRequest(number: $number) {
      reviewThreads(first: 100, after: $after) {
        nodes { id isResolved comments(first: 1) { nodes { author { login } pullRequestReview { id } } } }
        pageInfo { hasNextPage endCursor }
      }
    }
  }
}"""
RESOLVE_THREAD = """mutation ResolveReviewThread($threadId: ID!) {
  resolveReviewThread(input: {threadId: $threadId}) { thread { id isResolved } }
}"""


def _graphql(request, query, variables):
    """A GraphQL call whose refusal raises. GitHub answers a refused query or
    mutation with HTTP 200 and an `errors` list; resolveReviewThread, for one,
    is refused to a token without contents: write (PR #164, 2026-11-03)."""
    value = request("/graphql", {"query": query, "variables": variables})
    errors = value.get("errors") if isinstance(value, dict) else None
    if errors:
        messages = "; ".join(str(item.get("message")) if isinstance(item, dict) else str(item) for item in errors)
        raise ValueError("GraphQL: " + messages[:300])
    return value


def _resolve_old_threads(repository, pr_number, posted_review_node, request):
    owner, name = repository.split("/", 1)
    after = None
    while True:
        variables = {"owner": owner, "name": name, "number": pr_number, "after": after}
        value = _graphql(request, THREADS_QUERY, variables)
        threads = value["data"]["repository"]["pullRequest"]["reviewThreads"]
        for thread in threads.get("nodes") or []:
            if not isinstance(thread, dict):
                continue
            comments = ((thread.get("comments") or {}).get("nodes") or [])
            first = comments[0] if comments and isinstance(comments[0], dict) else {}
            author = first.get("author") or {}
            first_review = first.get("pullRequestReview") or {}
            if (not thread.get("isResolved") and author.get("login") in graphql_bot_logins()
                    and first_review.get("id") != posted_review_node):
                try:
                    _graphql(request, RESOLVE_THREAD, {"threadId": thread["id"]})
                except Exception as error:
                    print(f"review thread resolution failed: {type(error).__name__}: {str(error)[:300]}")
        page = threads["pageInfo"]
        if not page.get("hasNextPage"):
            return
        after = page.get("endCursor")
        require(isinstance(after, str) and after, "Invalid review thread cursor")


def _current_state(pr, repository, pr_number):
    same = (isinstance(pr, dict) and pr.get("number") == pr_number
            and _same_repository(pr.get("head"), repository) and _same_repository(pr.get("base"), repository))
    if not same or pr.get("state") != "open" or pr.get("draft") is not False:
        return "gone"
    if pr.get("base", {}).get("ref") != "main":
        return "retargeted"
    return "ok"


def _load_pass(directory, meta):
    """One pass's validated review, or the reason it has none."""
    result_path = directory / "result.json"
    if not result_path.exists():
        raise ValueError(failure_notice(directory, PASS_FAILURE_STAGES))
    raw_result = result_path.read_bytes()
    require(len(raw_result) <= MAX_MODEL_RESULT_BYTES, "Oversized review output")
    return validate_result(strict_json(raw_result), meta)


def _load_usage(directory):
    try:
        raw = (directory / "usage.json").read_bytes()
        value = strict_json(raw) if len(raw) <= 4000 else None
    except (OSError, ValueError):
        return None
    return value if isinstance(value, dict) else None


def combine(passes):
    """The two passes as one review for verdict(): it approves or requests
    changes only when both passes finished and were valid, and every finding
    of either pass counts. Only a finding both passes made word for word is
    kept once: two findings at the same lines can be different defects, or
    one minor and one blocking, and neither may hide the other."""
    present = [(name, label, review) for name, label, review in passes if review is not None]
    findings = []
    seen = set()
    for name, _, review in present:
        for finding in review["findings"]:
            key = tuple(finding[field] for field in ("path", "side", "line", "end_line", "category",
                                                     "severity", "priority", "title", "evidence"))
            if key not in seen:
                seen.add(key)
                findings.append(finding | {"pass": name})
    findings.sort(key=lambda finding: (finding["severity"] != "blocking", finding["priority"]))
    everyone = len(present) == len(passes)
    return {
        # A missing pass is an incomplete review, not an invalid one: the
        # other pass's findings still go on their lines.
        "valid": bool(present) and all(review["valid"] for _, _, review in present),
        "complete": everyone and all(review["complete"] for _, _, review in present),
        "complete_review": everyone and all(review["complete_review"] for _, _, review in present),
        "dropped_blocking": any(review["dropped_blocking"] for _, _, review in present),
        "dropped": sum(review["dropped"] for _, _, review in present),
        "omitted": sum(review["omitted"] for _, _, review in present),
        "summaries": [(label, review["summary"]) for _, label, review in present],
        "findings": findings,
    }


def publish(event, directory, enabled=False, request=api):
    # No duplicate check: a same-repository pull request can post as
    # github-actions[bot] with any marker from its own workflow, so an earlier
    # review proves nothing. A rerun posts again; stale approvals are dismissed
    # and superseded threads resolved below.
    repository, head_sha = trigger(event)
    try:
        pr = find_pr(repository, head_sha, request)
    except NoPullRequest:
        print(f"no open pull request for {head_sha}; nothing published")
        return "nothing published"
    pr_number = pr["number"]
    root = f"/repos/{repository}/pulls/{pr_number}"
    listing_error = None
    try:
        current_files = _file_list(repository, pr, request)
    except (ValueError, KeyError, TypeError, OSError) as error:
        current_files, listing_error = None, error
    if current_files is not None and docs_only(current_files):
        print(f"pull request {pr_number} changes documentation only; not reviewed")
        if not enabled:
            return "dry-run: skipped: documentation only"
        # Nothing to review, but an approval left on an earlier head (one that
        # changed code before it was reverted) must not stand for this one.
        try:
            _dismiss_stale_approvals(repository, pr_number, head_sha, request)
        except Exception as error:
            print(f"stale approval cleanup failed: {type(error).__name__}: {str(error)[:300]}")
        return "skipped: documentation only"
    base_sha = pr.get("base", {}).get("sha")
    require(isinstance(base_sha, str) and SHA.fullmatch(base_sha), "Invalid current base SHA")
    current_merge_base = merge_base(repository, base_sha, head_sha, request)
    expected = {"repository": repository, "pr": pr_number, "head_sha": head_sha}
    meta = expected | {"merge_base_sha": current_merge_base, "files": [], "reviewable": [],
                       "unreadable_files": [], "removed_files": [], "added_files": [],
                       "line_limits": {"head": {}, "base": {}},
                       "changed_lines": {"head": {}, "base": {}}, "diff_lines": {"head": {}, "base": {}}}
    review = None
    reason = None
    usages = {}
    try:
        if listing_error is not None:
            raise listing_error
        raw_meta = (directory / "metadata.json").read_bytes()
        require(len(raw_meta) <= MAX_METADATA_BYTES, "Oversized metadata")
        loaded_meta = strict_json(raw_meta)
        _metadata(loaded_meta, expected)
        # main taking in part of the branch moves the merge base, and with it
        # the diff and every base-side line the result points at.
        require(loaded_meta["merge_base_sha"] == current_merge_base,
                "검토 중 PR의 merge base가 바뀌었습니다. 이전 결과는 적용하지 않으며 다시 검토해야 합니다.")
        require([item["filename"] for item in current_files] == loaded_meta["files"],
                "Changed file list does not match metadata")
        meta = loaded_meta
        passes = []
        reasons = []
        for name, label in PASSES:
            usages[name] = _load_usage(directory / name)
            try:
                result = _load_pass(directory / name, meta)
            except (ValueError, KeyError, TypeError, OSError) as error:
                reasons.append(f"{label}: {str(error)[:1000]}")
                passes.append((name, label, None))
                continue
            if not result["valid"]:
                reasons.append(f"{label}: {result['reason'] or 'Invalid review result'}")
            elif not result["complete"]:
                reasons.append(f"{label}: 모델이 전체 검토를 완료하지 못했습니다.")
            passes.append((name, label, result))
        if all(review_ is None for _, _, review_ in passes) and all(
                text.endswith(QUOTA_NOTICE) for text in reasons):
            # Both passes refused for want of credit: the short notice alone.
            raise ValueError(QUOTA_NOTICE)
        # One pass out of credit is a pass that did not finish; the other
        # pass's findings are still posted.
        review = combine(passes)
        reason = "\n".join(reasons) or None
    except (ValueError, KeyError, TypeError, OSError) as error:
        reason = str(error)[:1000]
        review = None
        if isinstance(error, FileNotFoundError):
            try:
                reason = failure_notice(directory)
            except (ValueError, KeyError, TypeError, OSError):
                reason = "입력이나 결과 아티팩트를 읽을 수 없어 검토를 완료하지 못했습니다."

    decision = verdict(review, meta) if review is not None else "COMMENT"
    kind = "review" if decision != "COMMENT" or (review is not None and review["complete"] and not reason) else "notice"
    current = request(root)
    state = _current_state(current, repository, pr_number)
    if state == "gone":
        print(f"pull request {pr_number} is no longer open and reviewable; nothing published")
        return "nothing published"
    if current.get("head", {}).get("sha") != head_sha:
        decision, kind = "COMMENT", "stale"
        reason = "검토 중 PR의 head SHA가 바뀌었습니다. 이전 결과는 적용하지 않으며 최신 커밋을 다시 검토해야 합니다."
        review = None
    elif state == "retargeted":
        decision, kind = "COMMENT", "stale"
        reason = "PR의 base 브랜치가 main이 아니므로 검토 결과를 적용하지 않았습니다."
        review = None

    findings = review["findings"] if review else []
    inline_findings = ([finding for finding in findings if _inline(finding, meta)]
                       if review is not None and review["valid"]
                       and kind not in ("stale", "oversize") else [])
    body_findings = [finding for finding in findings if finding not in inline_findings]
    body, kept_body, oversize = _bounded_body(meta, review, kind, reason, body_findings, usages=usages)
    posted_complete = (review is not None and review["complete_review"] and not oversize
                       and len(kept_body) == len(body_findings))
    if oversize:
        decision, kind, inline_findings = "COMMENT", "oversize", []
    comments = [_inline_comment(finding, meta) for finding in inline_findings]
    require(decision in ("APPROVE", "COMMENT", "REQUEST_CHANGES"), "Unknown review event")
    if not enabled:
        return "dry-run: " + decision

    payload = {"commit_id": current["head"]["sha"], "event": decision, "body": body, "comments": comments}
    posted_event = decision
    try:
        posted = request(root + "/reviews", payload)
    except urllib.error.HTTPError as error:
        if error.code != 422:
            raise
        detail = _github_error(error)
        if decision == "APPROVE" and _approval_error(detail):
            posted_event = "COMMENT"
            approval_body, approval_kept, approval_oversize = _bounded_body(
                meta, review, kind, reason, body_findings, APPROVAL_REFUSED.strip(), usages)
            posted_complete = (posted_complete and not approval_oversize
                               and len(approval_kept) == len(body_findings))
            approval_comments = [] if approval_oversize else comments
            posted = request(root + "/reviews", payload | {
                "event": "COMMENT", "body": approval_body, "comments": approval_comments,
            })
        elif inline_findings:
            fallback_note = "GitHub가 인라인 댓글 위치를 거부해 지적을 리뷰 본문에 옮겼습니다."
            fallback_body, fallback_kept, fallback_oversize = _bounded_body(
                meta, review, kind, reason, findings, fallback_note, usages)
            posted_complete = (posted_complete and not fallback_oversize
                               and len(fallback_kept) == len(findings))
            posted_event = "COMMENT" if fallback_oversize else decision
            posted = request(root + "/reviews", {"commit_id": current["head"]["sha"],
                                                   "event": posted_event, "body": fallback_body, "comments": []})
        else:
            raise

    latest = None
    try:
        latest = request(root)
        if (latest.get("head", {}).get("sha") != current["head"]["sha"] and posted_event == "APPROVE"
                and type(posted.get("id")) is int):
            _dismiss(repository, pr_number, posted["id"],
                     "게시 뒤 새 커밋이 올라와 이전 승인을 해제합니다.", request)
    except Exception as error:
        print(f"post-review head check failed: {type(error).__name__}: {str(error)[:300]}")
    try:
        if latest is None:
            latest = request(root)
        current_head = latest.get("head", {}).get("sha")
        require(isinstance(current_head, str) and SHA.fullmatch(current_head), "Invalid current head")
        _dismiss_stale_approvals(repository, pr_number, current_head, request)
    except Exception as error:
        print(f"stale approval cleanup failed: {type(error).__name__}: {str(error)[:300]}")
    try:
        posted_node = posted.get("node_id") if isinstance(posted, dict) else None
        if (posted_complete and latest is not None
                and _current_state(latest, repository, pr_number) == "ok"
                and latest.get("head", {}).get("sha") == head_sha and isinstance(posted_node, str)):
            _resolve_old_threads(repository, pr_number, posted_node, request)
    except Exception as error:
        print(f"review thread cleanup failed: {type(error).__name__}: {str(error)[:300]}")
    return posted_event


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=("prepare", "publish"))
    parser.add_argument("--directory", type=Path, required=True)
    parser.add_argument("--git", type=Path, help="where prepare makes its bare clone")
    parser.add_argument("--event", type=Path, help="the workflow_run event; GITHUB_EVENT_PATH when left out")
    args = parser.parse_args()
    event = strict_json((args.event or Path(os.environ["GITHUB_EVENT_PATH"])).read_bytes())
    if args.mode == "prepare":
        try:
            require(args.git is not None, "prepare needs --git")
            outcome = prepare(event, args.directory, args.git)
        except Exception as error:
            args.directory.mkdir(parents=True, exist_ok=True)
            reason = f"HTTP {error.code}" if isinstance(error, urllib.error.HTTPError) else str(error)[:800]
            (args.directory / "failure.json").write_text(json.dumps(
                {"stage": "prepare", "reason": f"{type(error).__name__}: {reason}"}), encoding="utf-8")
            raise SystemExit("Input preparation incomplete; publisher will submit a COMMENT notice") from None
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
            output.write(f"result={outcome}\n")
        print("documentation only; the review is skipped" if outcome == "docs" else "review data prepared")
    else:
        try:
            result = publish(event, args.directory, os.environ.get("REVIEW_PUBLISH") == "true")
            if result != "nothing published":
                print(result)
        except Exception as error:
            raise SystemExit(
                f"Review/notice publication not confirmed ({type(error).__name__}). "
                "Inspect GitHub before retrying; no RC/Approval fallback."
            ) from None


if __name__ == "__main__":
    main()
