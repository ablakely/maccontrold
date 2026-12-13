# Development instructions

## Scope and workflow

Work within the existing owner-authorized ablakely/maccontrold repository. Read README.md, ROADMAP.md, docs/architecture.md and the current MacControl integration contract before changes. Inspect git status and remote checkpoints; preserve concurrent work. Use C/GLib/GIO and Meson unless an evidence-backed change is agreed.

Continue autonomously through authorized source, synthetic testing, documentation and package-staging tasks. After a meaningful tested checkpoint, update ROADMAP.md and commit, publish normally to an authorized development branch, and select the next independent unfinished task. Do not force-push or bypass branch protections or tool approval requirements. Never stop just because a test or checkpoint passed. If blocked on physical evidence, document the owner action and continue other work. Stop on owner request, tool-enforced limit, or when no authorized work remains.

Do not create other remote repositories. Do not duplicate or overwrite active development in macfand, linux-crackbook, mac-overview or mac-connect. Coordinate interface changes and package ownership. Confirm project license with owner before importing third-party code.

## Safety

Initial implementation is read-only, synthetic-first. No live hardware mutations, root service deployment, host package installation, fan writes, SMC key writes, GMUX/PCI power changes, experimental Radeon runtime PM activation, GRUB/EFI changes or thermal-protection changes without separate explicit owner approval. Do not modify the working Xorg/i3 display layout or user configuration during development. Do not capture the active desktop or inject input without approval.

Prefer existing provider APIs, least privilege and bounded operations. Separate system and user-session trust boundaries. Validate caller identity and permissions for future typed mutations. Do not use unrestricted shell execution or arbitrary paths in D-Bus methods. Avoid querying suspended GPUs in ways that wake them. Never take over macfand cooling policy.

Display changes must be validated and reversible with explicit confirmation, rollback timeout, and recovery after partial failure. X11 mixed-DPI behavior must be measured rather than promised. Do not use the unsuccessful transform experiments as a production recipe.

## Tests and checkpoints

Use isolated synthetic sysfs roots, private D-Bus sockets and disposable Xvfb/i3 environments. Never replace live system providers in tests. Cover malformed input, bounds, timeouts, stale/unavailable data, service restarts, authorization refusal, concurrent requests and rollback. Use normal builds, compiler warnings, ASan/UBSan and static analysis where supported. Record actual execution results; distinguish compilation, fixture tests, isolated GUI tests and physical tests. If sandbox restrictions prevent a test, report them, use approved test-only escalation when available, and do not weaken system security.

For each checkpoint record commit SHA, changed production paths, test commands/results, limitations, remaining work and next task. Keep API documentation, roadmap and packaging synchronized. No stable release or host activation claim based only on synthetic tests.
