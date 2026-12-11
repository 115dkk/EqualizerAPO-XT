# Third-party text in the ASTRA review

The review guides in this folder adapt text from three sources. They are CI
tools: nothing here is built into or shipped with EqualizerAPO-XT.

| Source | License | Used in | What was taken and changed |
| --- | --- | --- | --- |
| [Google Engineering Practices](https://github.com/google/eng-practices/tree/3bb3ec25b3b0199f4940b1aa75f0ac5c5753301c/review/reviewer), commit `3bb3ec2`, Copyright Google LLC | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) | `guide-code.md` | "The Standard of Code Review", "What to look for in a code review" and "How to write code review comments", condensed and rewritten for a model reviewer. The parts only a person can do (demos, escalation, mentoring, praise) are left out. |
| [OpenAI Codex review rubric](https://github.com/openai/codex/blob/81de4f251cfdaf32ecb85e2160ebfc11a562d44b/codex-rs/prompts/templates/review/rubric.md), commit `81de4f2`, Copyright OpenAI | [Apache-2.0](https://www.apache.org/licenses/LICENSE-2.0) | `guide-code.md` | The flagging bar, the comment rules, the priorities and the rule attribution, kept in substance. The output format is replaced by `result.schema.json`, and a way to work through a change with tools is added. |
| [anthropics/claude-code-security-review](https://github.com/anthropics/claude-code-security-review/tree/0c6a49f1fa56a1d472575da86a94dbc1edb78eda), commit `0c6a49f`, Copyright (c) 2025 Anthropic | MIT (full notice below and in the file head) | `guide-security.md` | The objective, the confidence floor, the analysis phases, the severity and confidence scales, the false-positive filtering and the precedents of `.claude/commands/security-review.md` and `claudecode/prompts.py`. The categories are replaced by this project's attack surface, the exclusions and precedents are checked against `SECURITY.md`, the project's own accepted designs are added, and the report is replaced by `result.schema.json`. |

## MIT License (anthropics/claude-code-security-review)

```text
MIT License

Copyright (c) 2025 Anthropic

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
