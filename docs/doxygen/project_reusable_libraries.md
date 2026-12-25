@page project_reusable_libraries Reusable libraries

This page indexes the supported, documented C++ libraries in GameWIP and lists
internal foundation support separately. Supported libraries have a landing
page and quick start; focused guides cover their concepts, examples, validation,
troubleshooting, and package boundaries where those topics apply. Generated
reference pages describe their public symbols.

Start with a library's landing page when you need to understand its model or
decide whether it is the right dependency. Use its generated namespace and
class pages while coding, when the exact contract of a function or type matters.
The dependency graph and repository ownership rules are in @ref
project_structure.

## Foundation libraries

- @subpage status - Shared operation outcomes, optional diagnostics, and value-bearing results.
- @subpage unicode - Strict Unicode validation, conversion, scalar traversal,
  and grapheme traversal.
- @subpage hid - Portable HID descriptor parsing, canonical generation, report codecs,
  and versioned usage data.
- @subpage hid_device - Native HID device discovery and report transport.
- @subpage io - Shared byte-reader, byte-writer, transfer, status, and UTF-8
  text contracts.
- @subpage filesystem - Paths, files, directories, metadata, locking, sharing,
  and atomic replacement.
- @subpage terminal - Standard-stream I/O, terminal sessions and events,
  styling, capabilities, and control operations.

## Internal foundation support

- @subpage internal_base - Source-tree-only checked arithmetic and typed Win32
  procedure lookup shared by independent implementations.

## Engine libraries

- @subpage input_library - Portable frame capture, device discovery, raw controls, and optional Windows attachment.
- @subpage action_library - Declarative actions, editable bindings, contexts, and frame evaluation over Input.
- @subpage desktop_library - Native windows, displays, events, clipboard and
  drag/drop data exchange, dialogs, shell integration, accessibility, and
  renderer/native integration.
- @subpage window_manager_library - Application windows, shared multi-surface
  Input, managed Action processors, close policy, and owner-thread coordination.

## Tool libraries

- @subpage logger - Asynchronous structured logging with registered sources,
  configurable colored layouts, synchronous emergency reports, sinks,
  filtering, health, and lifecycle.
- @subpage assert - Fatal assertions, recoverable checks, debug breaks, and
  optional interactive failure handling.
- @subpage test_support - Reusable test runners, expectations, reports,
  fixtures, process isolation, manual checks, and stress helpers.

## Related pages

- @ref project_structure
- @ref project_extending
- @ref project_library_compatibility
