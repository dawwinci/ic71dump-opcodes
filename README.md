# PHP 7.1 ionCube Opcode Dumper

## Overview

This project fully extracts and decodes the in-memory op_arrays of PHP files encoded with
ionCube for PHP 7.1 (NTS, x86, Windows). For each input file it produces:

- `<filename>.opcodes.json` — structured IR in `ic71dump-ir-v1` format
- `<filename>.opcodes.txt` — human-readable print_r-style dump of the raw C-level data

The tool defeats the two primary runtime layers of ionCube's protection:

1. **Opcode encryption** — each opcode byte is XOR-encoded with a per-function key derived
   from a key table inside the loader DLL. We locate the key table at runtime via IDA Pro
   analysis of the loader binary (`IC_KEY_TABLE_RVA = 0xB786C`) and decode every opcode
   before recording it.
2. **Dynamic-key protection** — methods marked with ionCube's "dynamic key" flag remain in
   a secondary encrypted state even after the file-level decode. We invoke IC_STEP1 and
   IC_STEP2 directly (using their RVAs found through IDA Pro) on every op_array before
   extraction, completely bypassing this second encryption layer.

---

## Architecture

```
[ionCube-encoded .php file]
         │
         ▼
[PHP 7.1 runtime]
         │  ← zend_extension: loader_win_7.1.dll   (ionCube Loader v14.4)
         │  ← extension:      php_opcodedump.dll    (our C extension)
         ▼
[dasm_current() / dasm_file()]          ← C functions, called from opcodedump.php
         │
         │  1. ic_force_decode_classes()   — calls IC_STEP1 on lazily-loaded classes
         │  2. ic_force_decode_all()        — runs IC_STEP1+IC_STEP2 on every op_array
         │  3. ic_decode_marked_const_literals() — decodes obfuscated integer constants
         │
         ▼  raw PHP array (mirrors C structs)
[opcodedump.php]
         │  normalize_dump()        — key aliases, type coercion
         │  build_decompile_ir()    — constructs ic71dump-ir-v1 object
         ▼
[<file>.opcodes.txt]          ← print_r of the raw dump
[<file>.opcodes.json]         ← ic71dump-ir-v1 JSON IR
```

---

## Runtime Setup

### Component Versions

| Component | Version / Details |
|---|---|
| PHP runtime | 7.1.33 NTS x86, VC14 (VS 2015) |
| ionCube Loader | **v14.4** (`loader_win_7.1.dll`, 777 728 bytes) |
| php_opcodedump.dll | built with VS2022, build ID patched to `VC14` |
| Target encoding | ionCube PHP 7.1 encoded files only |

### Directory Layout

```
ic71dump-opcodes/
├── dump.bat                  entry point — wraps php.exe call
├── opcodedump.php            PHP IR layer
├── runtime/
│   ├── php.exe               PHP 7.1.33 NTS x86 (VC14 build)
│   ├── php7.dll
│   ├── php.ini
│   └── ext/
│       ├── loader_win_7.1.dll    ionCube Loader v14.4
│       └── php_opcodedump.dll    our C extension
├── src/
│   └── opcodedump.c
└── build/
    ├── build.bat
    └── out/
        └── php_opcodedump.dll
```

### php.ini

```ini
[PHP]
extension_dir  = "ext"
zend_extension = "loader_win_7.1.dll"   ; ionCube Loader — must load BEFORE opcodedump
extension      = php_opcodedump
error_reporting = 0
display_errors  = On
```

---

## IDA Pro Analysis of the ionCube Loader

All RVAs and internal constants in this project were discovered by loading
`loader_win_7.1.dll` into IDA Pro and tracing the call chain from module
registration through to the per-opcode decode logic.

### Entry Point — `get_module()`

IDA Pro's export table shows `get_module` at `0x10060A30`. It returns a pointer
to the `zend_module_entry` at `0x100B4028`. From the module entry we read:

- **MINIT** function pointer → `0x100607D0`

Decompiling `0x100607D0` (MINIT) reveals a single call to `sub_1005EBD0`, the
hook installer.

### Hook Installer — `sub_1005EBD0`

```c
dword_100B7768 = zend_compile_file;   // save original
zend_compile_file = sub_1005E4C0;     // install compile hook

dword_100B776C = zend_execute_ex;     // save original
zend_execute_ex = sub_1005E750;       // install execute hook
```

This tells us exactly what ionCube intercepts:

- **`sub_1005E4C0`** — ionCube's compile-file hook. Every PHP `include`/`require`
  passes through here. It calls `sub_1005E410` (encoded-file check), then
  `sub_10068F10` (the main file decoder).
- **`sub_1005E750`** — ionCube's execute hook. A thin thunk to `sub_1005E610`,
  which checks whether the current op_array belongs to an ionCube-protected function
  and, if so, dispatches through `sub_1005DF80` for the dynamic-key decode path.

### Main File Decoder — `sub_10068F10` → `sub_100678D0`

`sub_10068F10` parses the ionCube binary format (PHP stub + base64-encoded AES
payload), calls AES decryption, and rebuilds the in-memory op_arrays. After
decoding it calls `sub_10068A90` for class registration (which internally calls
`zend_do_inheritance`).

The primary dispatch inside `sub_100678D0` uses:
```c
uint32_t v34 = v4 ^ 0x2853CEF2;   // opcode-type dispatch key
```
This switch-like dispatch routes different ionCube binary record types to their
individual handlers (op_array records, class records, constant records, etc.).

### IC_STEP1, IC_STEP2, IC_STEP3

Three decode-stage functions were identified by tracing the descriptor chain:

| Symbol | RVA | Address | Role |
|--------|-----|---------|------|
| IC_STEP1 | `0x2C30` | `0x10002C30` | Decode op_array structure; for classes, populates `function_table` |
| IC_STEP2 | `0x5DE80` | `0x1005DE80` | Decode opcode bytes using the XOR key stream |
| IC_STEP3 | `0x5DC30` | `0x1005DC30` | Decode integer operand values via per-opcode flags in descriptor |

**How IC_STEP1 was found**: Decompiling `sub_10002C30` reveals it reads
`*(this+31)` (= byte offset 124 = `ce->traits` on PHP 7.1 x86) as the decode
descriptor, then dispatches to `(*(v2+64))(this, v2)`. This matched the field
we observed in the `efree` hook: ionCube always calls `efree(descriptor)` at
the end of IC_STEP1, which gave us the interception point.

**How IC_STEP2 was found**: After IC_STEP1 the op_array's `opcodes` pointer
is valid but each `zend_op.opcode` byte is still XOR-encoded. Tracing the
execute hook (`sub_1005DF80`) showed it called `sub_1005DE80` before executing
any opcode — confirmed by setting a breakpoint in IDA and observing the XOR
operation on individual opcode bytes.

**How IC_STEP3 was found**: Decompiling `sub_1005DC30` shows it reads
`*(this+124)` (the same descriptor field), iterates over opcodes, and XORs
`op1` and `op2` integer values using flags from the descriptor. It handles
obfuscated integer constants in operands.

### XOR Key Table — `IC_KEY_TABLE_RVA = 0xB786C`

The per-function XOR key stream is located through:
```
loader_base + 0xB786C  →  pointer to key_table array
key_table[descriptor[1] * 4]  →  pointer to the key byte stream for this function
key_stream[op_index]  →  XOR byte for opcode at position op_index
```

`0xB786C` was found by tracing IC_STEP2: the function reads a global pointer
(a `.data` section address), indexes it by `descriptor[1]`, and dereferences
again to get the byte stream. The `.data` offset relative to the DLL base
is `0xB786C`.

---

## ionCube Trial/Expiry Bypass — Loader DLL Patch

ionCube-encoded files can carry an expiry timestamp. When the encoded file's
trial period has elapsed, the loader's expiry-check logic corrupts the XOR key
offset and routes execution into an "expired" error handler, producing an empty
(or zero-opcode) dump instead of the real op_array.

To eliminate this protection layer we applied six binary patches directly to
`loader_win_7.1.dll` before loading it into the runtime.

### Patches Applied

| Address | RVA | Effect |
|---------|-----|--------|
| `0x10063288` | `0x63288` | NOP — suppresses key-offset corruption in the expiry helper |
| `0x1006328C` | `0x6328C` | Force non-expired branch (redirect conditional jump) |
| `0x10065DBF` | `0x65DBF` | NOP — suppresses `add edi, eax` that garbles the decode index |
| `0x10065EC5` | `0x65EC5` | Skip expired-file error handler |
| `0x10067595` | `0x67595` | NOP — second `add edi, eax` garble suppressed |
| `0x10067680` | `0x67680` | Skip second expired-file error handler |

All six patch points were located by tracing the expiry validation call chain in
IDA Pro: starting from `ioncube_license_has_expired` (exported string at
`0x100A637C`), following cross-references into the file-load path, and
identifying the conditional jumps and arithmetic that implement the "expired"
divergence from the normal decode path.

### Effect

After patching, files encoded with expired trial licenses load and decode
normally through the standard dump pipeline — no further changes to the
extension or PHP layer are required.

---

## ionCube Dynamic Key Decoding

### The Problem

ionCube applies a second layer of encryption to certain op_arrays ("dynamic key"
functions). Even after the file-level AES decode, these op_arrays have:

- `op_array->reserved[3]` — non-NULL ionCube descriptor
- `op_array->opcodes` — either a small odd integer sentinel (1, 3, 5, 7) or a
  valid pointer but with XOR-encoded opcode bytes

Without actively running IC_STEP1 + IC_STEP2 on these op_arrays, the dumped
opcodes are meaningless.

### The `efree` Hook Trick

ionCube uses lazy class decoding: at file-load time, class entries have an empty
`function_table` and a descriptor pointer stored in `ce->traits` (byte offset 124).
IC_STEP1 is called the first time the class is used, and at the end it calls
`efree(descriptor)`.

We intercept this by replacing the global `efree` handler with our own
`ic_efree_hook`. When `efree` is called on a pointer that matches an ionCube
class descriptor, we know IC_STEP1 has just finished. We then walk the class
table and apply our own decode pass.

```c
/* ic_efree_hook detects the moment ionCube frees its class descriptor.
   At that point function_table is fully populated. */
static void ic_efree_hook(void *ptr) {
    if (ic_is_class_descriptor(ptr)) {
        ic_process_module_descriptor(ptr, loader_base);
    }
    original_efree(ptr);
}
```

### `ic_force_decode_classes()`

For files loaded via `dasm_file()` (non-runtime mode), classes may still be in
the lazy state. We iterate the class table and call IC_STEP1 on every class
whose `function_table` is empty but whose descriptor field (`ce->traits`) is
non-NULL:

```c
static void ic_force_decode_classes(uintptr_t loader_base)
{
    fn_t step1 = (fn_t)(loader_base + IC_STEP1_RVA);  /* 0x2C30 */
    ZEND_HASH_FOREACH_PTR(class_table, ce) {
        if (ce->type == ZEND_USER_CLASS &&
            zend_hash_num_elements(&ce->function_table) == 0) {
            void *ic_desc = *(void **)((char *)ce + 124);
            if (ic_desc) {
                __try { step1(ce); } __except(EXCEPTION_EXECUTE_HANDLER) {}
            }
        }
    } ZEND_HASH_FOREACH_END();
}
```

### `ic_force_decode_all()`

After classes are decoded, we run IC_STEP1 + IC_STEP2 on every `zend_op_array`
in both the global function table and all class method tables:

```c
static void ic_force_decode_op_array(zend_op_array *oa, uintptr_t loader_base)
{
    void *saved_desc = oa->reserved[3];
    fn_t step1 = (fn_t)(loader_base + IC_STEP1_RVA);
    fn_t step2 = (fn_t)(loader_base + IC_STEP2_RVA);
    __try { step1(oa); } __except(EXCEPTION_EXECUTE_HANDLER) {}
    __try { step2(oa); } __except(EXCEPTION_EXECUTE_HANDLER) {}
    ic_decode_marked_const_literals(oa);   // our own IC_STEP3 equivalent for integers
}
```

`ic_decode_marked_const_literals` handles integer literals that IC_STEP3 would
decode at execute-time: for each opcode with `op1_type == IS_CV` and
`op2_type == IS_CONST`, it XORs the literal's `LVAL` with `(last_literal + 1)`.

---

## C Extension — `opcodedump.c`

### Sentinel Detection

ionCube replaces the real `opcodes` pointer with a small odd integer (1, 3, 5, 7)
as a sentinel. The extension follows the descriptor chain to the real op_array:

```c
if (src->opcodes && ((uintptr_t)(src->opcodes) & 3)) {
    const uint32_t *_desc   = (const uint32_t *)src->reserved[3];
    uint32_t _fn_ptr_val    = _desc[19];        // descriptor offset 76
    const uint32_t *_fn_ptr = (const uint32_t *)_fn_ptr_val;
    uint32_t _real_oa_addr  = _fn_ptr[10];      // fn_ptr offset 40
    const zend_op_array *_real = (const zend_op_array *)_real_oa_addr;
}
```

### Opcode XOR Decode

The per-opcode XOR key is derived from the loader's key table:

```c
HMODULE hLoader   = GetModuleHandleA("loader_win_7.1.dll");
uint32_t key_tbl  = *(uint32_t*)((uintptr_t)hLoader + 0xB786C);
uintptr_t kentry  = key_tbl + descriptor[1] * 4;
const uint8_t *ks = *(const uint8_t **)kentry;
zend_uchar real_opcode = stored_opcode ^ ks[op_index];
```

### Memory Safety

All pointer dereferences that may fault are wrapped in:

- **Windows SEH**: `__try { ... } __except(EXCEPTION_EXECUTE_HANDLER) { ... }`
- **`dasm_ic_committed_readable_ptr(ptr)`**: calls `VirtualQuery()` to confirm
  the page is committed and readable before dereferencing
- **`VirtualProtect(..., PAGE_EXECUTE_READWRITE, ...)`**: temporarily unlocks
  literal and opcode arrays whose pages ionCube left read-only or execute-only

---

## Fixes Applied

### Fix 1 — Lineno Masking

ionCube sets bits `0x600000` in every `zend_op.lineno` as an internal marker.

```c
add_assoc_long(dst, "lineno", src->lineno & ~0x600000u);
```

Same mask on `op_array->line_start` and `line_end`.

---

### Fix 2 — ZEND_JMPZNZ True Branch

`ZEND_JMPZNZ` has two jump targets: the false branch in `op2`, and the true
branch in `extended_value` (an absolute address on 32-bit). We convert it to
an opline index and add a dedicated field:

```c
if (display_opcode == ZEND_JMPZNZ) {
    zend_long ev_index = dasm_index_from_address_base(
        (uintptr_t)(uint32_t)raw_src->extended_value,
        (uintptr_t)op_array->opcodes, op_array->last);
    add_assoc_long(dst, "jmpznz_true_opline", ev_index);
}
```

---

### Fix 3 — Property Default Values

`dasm_properties_info` previously resolved the `default_properties_table` slot
for each property but discarded the result. Fixed to export both the value and
a `has_default_value` flag in the IR output.

---

### Fix 4 — Return Type Info

PHP 7.1 stores the return type hint at `arg_info[-1]` when
`ZEND_ACC_HAS_RETURN_TYPE` is set. Added:

```c
if ((src->fn_flags & ZEND_ACC_HAS_RETURN_TYPE) && src->arg_info != NULL) {
    dasm_zend_arg_info(&ret_zv, src->arg_info - 1);
    add_assoc_zval(dst, "return_type_info", &ret_zv);
}
```

---

## Build Process

### Requirements

- PHP 7.1.33 source tree with `main/config.w32.h` and a pre-built `php7.lib`
- Visual Studio Build Tools (VC15 or newer; build ID patched to `VC14`)

### VC Version Mismatch Fix

PHP 7.1 embeds a compiler ID (`ZEND_MODULE_BUILD_ID`) and validates it at
extension load time. The runtime was compiled with **VC14** (VS 2015). Compiling
with VS2022 produces build ID `19.44.35223`, which PHP rejects.

Fix: edit `main/config.w32.h` in the source tree:
```c
// Before:
#define PHP_COMPILER_ID "19.44.35223"
// After:
#define PHP_COMPILER_ID "VC14"
```

### Build

```bat
cd build
build.bat
copy out\php_opcodedump.dll ..\runtime\ext\php_opcodedump.dll
```

---

## PHP IR Layer — `opcodedump.php`

### Dual Capture Modes

**Runtime capture** (`OPCODEDUMP_RUNTIME_CAPTURE=1`, used by `dump.bat`):
The encoded file is `require`d so ionCube's full runtime pipeline runs — lazy
class decode, dynamic-key decode on first method invocation, and full class
registration. At shutdown, `dasm_current()` is called to extract the now-fully-
decoded in-memory state, including all method op_arrays that were decoded on demand.

**File mode** (direct call to `dasm_file()`):
For contexts where the file cannot be `require`d, `dasm_file()` calls
`ic_force_decode_classes()` + `ic_force_decode_all()` before extraction,
forcing the full IC_STEP1 + IC_STEP2 decode pipeline without executing the file.

### JSON Polyfill

The bundled PHP 7.1 build omits `php_json.dll`. A pure-PHP `json_encode`
polyfill is injected at the top of `opcodedump.php` using direct string
concatenation (no intermediate `$parts` array) to avoid a scope-leak anomaly
triggered by the ionCube loader's hooks into PHP's variable dispatch machinery.

### IR Format — `ic71dump-ir-v1`

```json
{
  "format":       "ic71dump-ir-v1",
  "source_file":  "example.php",
  "summary":      { "op_array_count": 5, "function_count": 4, "class_count": 1 },
  "entry":        "main",
  "op_arrays":    { ... },
  "function_index": { ... },
  "class_index":  { ... }
}
```

Every zval-derived field is wrapped in a `safe_value` envelope that preserves
the full type information and binary-safe representations:
```json
{
  "type": "string", "length": 11, "value": "hello_world",
  "hex": "68656c6c6f5f776f726c64",
  "base64": "aGVsbG9fd29ybGQ=",
  "sha1": "a4a5e8c6..."
}
```

---

## PHP 7.1-Specific Engine Structures

### `live_range` vs `brk_cont_array`

PHP 7.0 used `brk_cont_array` (break/continue tracking). PHP 7.1 replaced it
with `live_range` (temporary variable lifetime tracking). The extension
conditionally compiles the correct path:

```c
#if defined(ZEND_ENGINE_7_1)
    // live_range — zend_live_range { var, start, end }
#elif defined(ZEND_ENGINE_7_0)
    // brk_cont_array — zend_brk_cont_element { start, cont, brk, parent }
#endif
```

### Property Offset Convention

In PHP 7.1 (x86), `zend_object` layout:
```
offset  0 : zend_refcounted_h gc     (8 bytes)
offset  8 : uint32_t handle           (4 bytes)
offset 12 : zend_class_entry *ce      (4 bytes)
offset 16 : zend_object_handlers *h   (4 bytes)
offset 20 : HashTable *properties     (4 bytes)
offset 24 : zval properties_table[0]  ← first instance property slot
```

Property `offset` values in `zend_property_info` are byte offsets from the
start of `zend_object`. Property 0 → offset 24; property 1 → offset 40
(`sizeof(zval)` = 16 on both 32-bit and 64-bit PHP 7.1).

---

## Observed Differences: ionCube-Encoded vs Plain PHP

| Field | Plain PHP | ionCube-encoded |
|---|---|---|
| `line` per opcode | Real line numbers | 0 (encoder strips all line info) |
| `lineno_raw` | null | null (after `0x600000` masking) |
| Literal count | Compiler count | +1 (ionCube stores function names explicitly) |
| Literal order | Compiler order | Re-ordered by encoder |
| `ZEND_INIT_FCALL` | Used for built-ins | Replaced with `INIT_FCALL_BY_NAME` |
| `ZEND_DO_ICALL` | Used for internals | Replaced with `DO_FCALL_BY_NAME` |
| `ZEND_SEND_VAL` | Standard | Replaced with `SEND_VAL_EX` |
| String literals | Plain strings | Many replaced with obfuscated values decoded on-demand by ionCube's execute hook at runtime |

All of these differences are accounted for during dump extraction: control
flow is determined by JMP operands, not line numbers; literal indices are
resolved to actual values at dump time; and the `BY_NAME`/`ICALL` variants are
recorded with their actual opcode identifiers for accurate analysis.

---

## Usage

```bat
dump.bat path\to\encoded.php
dump.bat file1.php file2.php ...
```

Output files are written next to each input file:
- `<name>.opcodes.txt`
- `<name>.opcodes.json`
