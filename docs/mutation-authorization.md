# Mutation authorization contract

Status: design contract. The installed API remains read-only; no Polkit action,
privileged helper, mutation method, or write capability is installed.

## Authorization layers

1. A mutation must be a typed method owned by the provider responsible for the
   setting. Read-only calls remain available to local bus clients without
   `sudo` or Polkit prompts.
2. The service validates the requested capability, value range, current
   provider state, conflicts, and rollback behavior before asking for
   authorization. A read capability never implies write capability.
3. Authorization is checked against the original D-Bus invocation sender, not
   the daemon account or a client-supplied UID. Resolve the sender's Unix UID
   asynchronously on the same bus connection, bind the result to that unique
   name, and reject the request if the sender disconnects or changes before
   the operation starts.
4. Use a stable Polkit action ID for each distinct privileged operation, for
   example `org.maccontrol.maccontrold.set-charge-threshold`. Actions must
   describe the exact operation and target class. Do not add wildcard actions
   for arbitrary sysfs paths, SMC keys, PCI devices, or shell commands.
5. The current service runs as the unprivileged `maccontrold` account with
   kernel tunables protected and no capabilities. A successful Polkit check
   does not grant that process permission to write sysfs. Any future write
   path must use a narrowly scoped, separately reviewed privileged broker or
   an existing provider that authorizes the original caller. Do not make the
   whole daemon root or weaken its systemd sandbox to make a mutation work.

## Request and error behavior

- Inputs are typed, bounded, and canonical. Validate capability and current
  hardware support before authorization; validate again immediately before
  applying because providers can disappear or change.
- Mutation methods return the observed post-operation value. A request is not
  reported as applied merely because a write was accepted. When the outcome is
  uncertain after timeout or disconnect, report an explicit failure and
  reconcile through readback; never blindly retry a potentially non-idempotent
  operation.
- Initial stable D-Bus error names are
  `org.maccontrol.Maccontrold1.Error.Unsupported`, `InvalidArgument`,
  `NotAuthorized`, `ProviderUnavailable`, `Conflict`, `StaleData`,
  `Failed`, and `Internal`. Error details are bounded and must not include
  sensitive paths, credentials, or raw hardware identifiers. Unknown additive
  detail fields may be ignored by clients.
- `GetCapabilities` advertises a mutation only when provider support,
  authorization, and safe completion/readback are all available. Authorization
  denial is a normal request error, not a reason to hide a supported action.
- `GetPolicyOwnershipStatus` reports only possible conflicts. Active service
  units do not establish who last wrote a setting and cannot be used as an
  authorization or ownership decision for CPU or RAPL controls.

## Provider boundaries

| Operation | Initial direction | Authorization and safety gate |
|---|---|---|
| Select power profile | Use the existing power-profiles-daemon API directly from the user's D-Bus connection; the build-tree macctl prototype follows this path | Debian power-profiles-daemon 0.12 checks `net.hadess.PowerProfiles.switch-profile` against the original `sender` during `ActiveProfile` property setting. Preserve that provider check; do not proxy as the `maccontrold` service UID. Installed Polkit defaults and interactive prompting still vary by distribution and need qualification. |
| Set battery charge thresholds | Keep unsupported until a narrow privileged broker can validate the exact battery, supported ABI, start/end relationship, readback, and rollback | Polkit action must be tied to the original caller; never accept arbitrary device paths |
| Set backlight | Prefer the session/logind provider that already owns authorization | Keep user-session targeting explicit; do not make a system-wide arbitrary sysfs setter |
| Set CPU governor, EPP, or RAPL limits | Keep unsupported until a single policy owner and conflict arbitration are established | Unit-state diagnostics alone are insufficient; validate hardware limits and observed result |
| Change GMUX, PCI power state, or raw SMC keys | Unsupported | Requires separately qualified kernel/hardware support and a dedicated safety review |

Before adding any method, add private-bus tests for authorized and denied
callers, sender disconnect, malformed inputs, duplicate/overlapping requests,
provider loss, partial application, timeout, readback mismatch, and rollback.
Tests must use synthetic providers and must not touch physical controls.
