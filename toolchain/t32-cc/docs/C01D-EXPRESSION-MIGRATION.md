# C-01D — Canonical expression/member migration

## Changes

The compiler now gives each function a borrowed reference to the
translation-unit canonical type table. The expression type classifier
uses `local_t.canonical_type` and `type_kind_of` /
`type_referent` / `type_element` to classify local scalar, pointer
and array operands, and address-of expressions. It no longer derives
those expression types from the legacy `is_char`, `is_pointer` and
`is_array` flags.

Struct member loads and stores (both `.` and `->`) now look up
member names, offsets and byte-width in the canonical type graph via
`type_member`. The old `find_struct_member` lookup was deleted,
as were the duplicate offset, size and aggregate-size fields from
the legacy struct parser records.

The backend continues to consume resolved offsets and byte-access
bits in the expression/statement IR. These are emitted properties,
not a second struct layout calculation.

## Regression

The source-level C-01D bridge tests now cover integer and character
arrays with reads/writes, pointer address/dereference, padded struct
member reads/writes through both dot and arrow, and the earlier
function/declaration cases. The full `make test` suite is required
for acceptance.

## Remaining work — do not delete prematurely

The legacy source declarator parser still recognizes only a subset of
C, and legacy local flags remain in other parser and codegen paths.
The `expression_type_t` abstraction still handles a restricted
set of scalar and pointer types; it is not yet general C expression
typing. The old struct name/member list still exists for source
parsing, duplicate checks and construction of canonical tags.

Consequently this is **not** full C-01D completion. Removal of the
remaining parser/IR compatibility fields requires replacing their
remaining consumers, broadening declarator integration, and testing
compiled and executed programs.
