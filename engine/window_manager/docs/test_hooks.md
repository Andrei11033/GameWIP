@page window_manager_test_hooks Internal test hooks

## Availability

WindowManager failure injection is source-tree-only. Repository validation
enables it with `WINDOW_MANAGER_INTERNAL_TEST_HOOKS`, derived from
`GAMEWIP_TESTS_REQUIRED` for the WindowManager target.

## Include

Validation code may include
`window_manager/internal/test_hooks.h`. The header is not installed and is not
a supported consumer API. The internal namespace is
`GameWIP::WindowManager::Internal::TestHooks`.

## Reset rule

Call `resetFailures()` before each scenario and after each scenario's failure
injection. `failNextInputCapture()` arms one process-wide failure. The next
Manager Input capture that reaches the capture boundary consumes it and returns
`ResourceBusy` once. If no capture consumes it, reset it before another test.

Reset clears pending controls. It does not change Manager, Input, or Desktop
state; close those resources through their public APIs.

## Hook groups

`failNextInputCapture()` supports deterministic validation of the public
`UpdateResult::inputFailure` path, Action skipping for the failed update, and
elapsed-time carry to the next successful Action update.

## Restrictions

Do not include this header from installed consumer code. Do not rely on hook
symbols or behavior in production builds. Installed package validation builds
consumers without the internal test-hook definition.

## Related pages

- @ref window_manager_testing
- @ref window_manager_public_api
