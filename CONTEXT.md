# EqualizerAPO-XT

The words this project uses for its own ideas. General programming terms are not listed.

## Language

### Configuration

**Configuration**:
The text files the engine reads, starting at `config.txt` in the configuration folder.
_Avoid_: profile, preset, script

**Configuration tree**:
`config.txt` and every file it includes, directly or through another file. A file outside the tree is not playing.
_Avoid_: config set

**Command**:
A line's key together with what the engine does for it, such as `Preamp` or `Filter`. A line whose key is no command is an inert line.
_Avoid_: directive, statement, instruction

**Inert line**:
A line the engine passes over without a message because no command claims it. Comments are inert lines, and so is a misspelled command.
_Avoid_: unknown line, ignored line

**Gate**:
What keeps lines from running below a `Device:`, `If:` or `Stage:` that does not apply.
_Avoid_: scope, block condition

### Checking a configuration

**Check load**:
A load that reads a configuration with the engine's own commands and stops before anything runs. All gates are open, and no filter is initialized.
_Avoid_: dry run, parse, validation

**Read-back**:
What the engine understood of a line, written out again as a line. Words of the original that are missing from it had no effect.
_Avoid_: round trip, canonicalization

**Finding**:
One line and what is wrong with it. It is an *error* when the engine does not do what the line says, and a *warning* when the line works but probably not as meant.
_Avoid_: diagnostic, issue, violation

**Edit review**:
The answer to an AI that is about to change, or has just changed, a configuration. It holds only findings the change adds.
_Avoid_: lint, gate
