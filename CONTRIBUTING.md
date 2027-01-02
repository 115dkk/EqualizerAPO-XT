# Contributing to EqualizerAPO-XT

[한국어](CONTRIBUTING.ko.md)

Pull requests are welcome, and this project accepts them by default.

## Language

Write pull requests and issues in any language. Korean is preferred: it is a
less efficient language for AI, but it is the maintainer's first language, so
the maintainer is far more likely to read and answer it in person.

## Before you start

- For a large piece of work, open an issue first and say what you plan to do.
  The maintainer releases several times a day, so work started without notice
  may already be done or in progress. Work in progress is listed under
  "Project Status" in the README and in the open issues and pull requests.
- Do not open a public issue or pull request for a suspected security
  vulnerability. Report it privately as [SECURITY.md](SECURITY.md) describes.

## When a pull request is closed

A pull request is closed in these ten cases only.

- **A. Trolling:** a pull request made to prank or harass. The author is also
  blocked, without exception.
- **B. Using pull requests for something other than changing the project:**
  for example, a pull request whose description holds nothing but an advert
  for illegal gambling or betting, or one that slips a link to an illegal
  betting site into a document. As with A, the author is also blocked, without
  exception.
- **C. A pull request that contains serious false statements:** for example,
  one that claims to add a feature that was never added, makes up measurements
  or logs, claims to fix a bug that does not exist, or presents someone else's
  code as the author's own. If it is judged deliberate, or the author has opened
  three or more such pull requests, the author is blocked from the repository.
  Saying that a test passed when it was not run may be a mistake and is not
  taken as deliberate by itself, but the pull request may still be closed.
- **D. A pull request that changes nothing that matters:** one that, once
  merged, makes no difference to users, to the maintainer or to anyone reading
  the documents. Adding a single English article to a document nobody reads,
  or changing only whitespace or line breaks for no reason, are examples. A
  fix to a wrong command, a broken link or a typo in a document users actually
  read is not this case, however small.
- **E. A flat violation of the latency policy:** a pull request that breaks
  rule 1 (add no delay in the default state) or rule 3 (no hidden buffering to
  cover a problem) under "What to keep" in the
  [latency policy](docs/LatencyPolicy.md). A pull request that misses one of
  the other rules (an option with its cost stated, channel alignment, latency
  reporting, sample-position tests and so on) is not closed; it gets a change
  request.
- **F. A change that has to drop backward compatibility:** for example, one
  after which existing configuration files or saved settings can no longer be
  read.
- **G. A port to another language or framework:** a rewrite in Rust, a
  web-view frontend and the like.
- **H. Work XT has already finished, submitted again**
- **I. A feature or app wholly unrelated to EqualizerAPO-XT:** a pull request
  that suddenly adds video playback, or puts a new app unrelated to this
  project into the repository. The project covers system-wide audio
  processing on Windows: the APO engine, the Editor, the Device Selector, the
  ASIO wrapper, plug-in hosting and the tools around them. The Android port
  (a beta, described in the README) brings the same engine and Editor to a
  phone and is part of the project too.
- **J. Anything else that tries to take the project the opposite way from the
  direction it has set**

## Review and merging

A pull request that can be taken as it is gets approved and merged right away.
Most contributions need changes, though, and then the maintainer leaves a
change request (Request changes). A change request means the pull request will
be accepted.

A pull request is merged once CI passes. For a first-time contributor, CI
starts after the maintainer approves the workflow run.

### When there is no answer

If a week passes after a change request with no commit or comment, the
maintainer leaves a reminder comment. If another week passes with no commit or
comment, **the maintainer adds commits on top and merges it.** A pull request
with a change request is not dropped, but a timely answer helps everyone.

### Hotfixes

For a fix that has to ship urgently (a hotfix), or a feature just as urgent,
the maintainer may add commits and merge right away without a change request.
The maintainer does not have much time. Thank you for understanding.

### How the maintainer adds commits

The maintainer only adds new commits on top of the contributor's commits, and
never rewrites them or force-pushes. Pull requests are squash-merged: the
contributor's commits and the maintainer's are combined into one commit when
they land on main.

For that the maintainer has to be able to push to the pull request's branch.
Leave **Allow edits by maintainers** ticked when you open the pull request.
When the fork has workflows, the box reads "Allow edits and access to secrets
by maintainers"; the maintainer does not touch the fork's workflows or
secrets.

The option exists only on forks owned by a personal account; a fork owned by
an organization cannot turn it on. Fork to a personal account where you can.

Fork `115dkk/EqualizerAPO-XT`, not the original project. A fork of another
repository can still send a pull request, but GitHub has refused the
maintainer's push to such a fork with the option on
([#708](https://github.com/115dkk/EqualizerAPO-XT/pull/708)). If you already
work in one, add `115dkk` under the fork's **Settings → Collaborators**.

If the option is off, the fork cannot turn it on, or the push is refused, the
maintainer opens a new pull request carrying the contributor's commits, links it
from the original pull request and closes the original. The contributor's
changes still land on main with the new pull request.

### Credit

A squash merge combines a pull request's commits into one, so the
contributor's own commits do not remain on main. Every squashed commit that
contains an outside contribution therefore names the contributor in a
`Co-authored-by:` line, including when the maintainer finished the work.

## Pull requests made with AI

The maintainer is a *vibe coder*, so pull requests made with AI are of course
accepted. You do not need to read a single line of the code. Please accept
that an AI may review the code instead of the maintainer.

- Claude Code reads [CLAUDE.md](CLAUDE.md) on its own, and tools such as Codex
  read [AGENTS.md](AGENTS.md), which points to CLAUDE.md. The build commands,
  tests and code rules are in CLAUDE.md.
- In the pull request's description, say in your own words what the problem
  was. That is what a reviewer needs most.
- Say which builds or tests you ran, or that you ran none.

## License

EqualizerAPO-XT's code is licensed under the GNU General Public License,
version 2 or (at your option) any later version (GPL-2.0-or-later).
Contributed code comes in under the same terms; opening a pull request means
you agree to them.

Start a new C++ file with the header below. The year is the year the file was
created; a GitHub user name is fine as the name.

```
/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 (contributor's name)
	Merged by 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
```

When you bring in code from another project, check that its license can be
combined with GPL-2.0-or-later. Code that can only be used under GPL version 3
or later, and code with no license, cannot go in. The same goes for code an AI
produced. A pull request containing such code is not closed; it gets a change
request for that part. For a license that asks for a notice, such as MIT, add
the notice to [ThirdPartyNotices.txt](ThirdPartyNotices.txt).

## Building and testing

You can open a pull request without building locally. CI builds the x64 AVX2
variant and runs the tests for every pull request. To build yourself, follow
[Building](README.md#building) in the README and "빌드와 검증" (build and
verification) in [CLAUDE.md](CLAUDE.md). `setup-build.ps1` downloads the
dependencies and Qt.

For a pull request that changes audio processing, read the
[latency policy](docs/LatencyPolicy.md)'s "What to keep" first.

## Code rules

Code in this repository follows [docs/CodeRules.md](docs/CodeRules.md). It
covers eight things:

1. passing the compiler and cppcheck;
2. ownership and object lifetime (RAII), including objects that come from
   Windows, C libraries and plug-in SDKs;
3. keeping implementation out of headers;
4. classes as a tool: no Java-style helper classes, and the forms of
   inheritance that are not accepted;
5. the architecture and the deep-module method it is designed by;
6. line endings;
7. the mistakes that are easy to make in Qt code;
8. addresses, positions and ranges, and why `std::span` does not make code safe
   by itself.

A pull request that does not follow them is not closed for it. One of two
things happens:

- **A change request.** The review names the rule and the place, and you fix
  it. As everywhere in this document, a change request means the pull request
  will be merged.
- **The maintainer fixes it.** For a small repair, a rule you could not have
  checked without building, or a pull request with no answer (see "When there
  is no answer"), the maintainer stacks commits on your branch that rewrite
  the code to follow the rules. This can change how your code is organised:
  a body moved from a header to a source file, a helper class turned into
  functions, a hand-released resource wrapped in an owner. What your change
  does is kept, and your name stays on the merged commit.

If you disagree with a rule, say so in the pull request or open an issue. The
rules can change; a pull request is not where they are bypassed.

## Rules you may miss

These are welcome, but if you miss them the maintainer fixes them at merge
time.

- Do not edit `version.h`. CI raises the version after the merge to main.
- You do not need to edit the CHANGELOG or the README; the maintainer writes
  those. This repository releases several times a day and moves the
  CHANGELOG's Unreleased section each time, so editing it in a pull request
  causes frequent conflicts.
- Title the pull request in Conventional Commits form (`fix:`, `feat:`,
  `docs:` and so on). The title becomes the squashed commit's title, and the
  prefix decides how the version goes up.
- C++ sources are UTF-8 (the build passes `/utf-8`). Keep new code and
  comments to ASCII where you can, and do not add or remove a byte order mark
  in a file you edit. Leave the line endings to git: the repository
  stores text with LF, and a checkout gets the line endings your own git
  settings ask for (`core.autocrlf`). `.gitattributes` covers every text file,
  so one you saved with CRLF is still stored with LF when you commit it.
- A single compiler warning or cppcheck finding fails CI.
