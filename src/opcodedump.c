/*
  +----------------------------------------------------------------------+
  | PHP Version 7                                                        |
  +----------------------------------------------------------------------+
  | Copyright (c) 1997-2017 The PHP Group                                |
  +----------------------------------------------------------------------+
  | This source file is subject to version 3.01 of the PHP license,      |
  | that is bundled with this package in the file LICENSE, and is        |
  | available through the world-wide-web at the following url:           |
  | http://www.php.net/license/3_01.txt                                  |
  | If you did not receive a copy of the PHP license and are unable to   |
  | obtain it through the world-wide-web, please send a note to          |
  | license@php.net so we can mail you a copy immediately.               |
  +----------------------------------------------------------------------+
  | Author:                                                              |
  +----------------------------------------------------------------------+
*/

/* $Id$ */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "php.h"
#include "php_ini.h"
#include "ext/standard/info.h"
#include "Zend/zend_vm_opcodes.h"
#include "php_opcodedump.h"
#include <stdint.h>
#ifdef PHP_WIN32
#include <windows.h>
#endif

void dasm_zend_op_array(zval *dst, const zend_op_array *src );

static inline uint32_t dasm_assoc_key_len(size_t key_len)
{
	return key_len > 0 ? (uint32_t) (key_len - 1) : 0;
}

static inline void dasm_add_assoc_long_ex(zval *arg, const char *key, size_t key_len, zend_long value)
{
	add_assoc_long_ex(arg, key, dasm_assoc_key_len(key_len), value);
}

static inline void dasm_add_assoc_bool_ex(zval *arg, const char *key, size_t key_len, zend_bool value)
{
	add_assoc_bool_ex(arg, key, dasm_assoc_key_len(key_len), value);
}

static inline void dasm_add_assoc_zval_ex(zval *arg, const char *key, size_t key_len, zval *value)
{
	add_assoc_zval_ex(arg, key, dasm_assoc_key_len(key_len), value);
}

static inline void dasm_add_assoc_null_ex(zval *arg, const char *key, size_t key_len)
{
	add_assoc_null_ex(arg, key, dasm_assoc_key_len(key_len));
}

#define add_assoc_long_ex dasm_add_assoc_long_ex
#define add_assoc_bool_ex dasm_add_assoc_bool_ex
#define add_assoc_zval_ex dasm_add_assoc_zval_ex
#define add_assoc_null_ex dasm_add_assoc_null_ex

/* If you declare any globals in php_opcodedump.h uncomment this:
ZEND_DECLARE_MODULE_GLOBALS(opcodedump)
*/

/* True global resources - no need for thread safety here */
static int le_opcodedump;
static zend_op_array *(*opcodedump_orig_compile_file)(zend_file_handle *file_handle, int type) = NULL;
static void (*opcodedump_orig_execute_ex)(zend_execute_data *execute_data) = NULL;
static zval opcodedump_captured_op_array;
static zval opcodedump_extra_function_table;
static zval opcodedump_extra_class_table;
static int opcodedump_captured_op_array_valid = 0;
static char opcodedump_captured_filename[4096];
static uint32_t opcodedump_compile_hook_seen = 0;
static uint32_t opcodedump_compile_hook_matched = 0;
static uint32_t opcodedump_compile_hook_captured = 0;
static uint32_t opcodedump_execute_hook_seen = 0;
static uint32_t opcodedump_execute_hook_matched = 0;
static uint32_t opcodedump_execute_hook_captured = 0;
static char opcodedump_execute_hook_last_filename[4096];
static char opcodedump_execute_hook_last_function[1024];
static char opcodedump_compile_hook_last_before[4096];
static char opcodedump_compile_hook_last_after[4096];
static char opcodedump_compile_hook_last_oa[4096];
static uint32_t opcodedump_internal_hook_seen = 0;
static uint32_t opcodedump_internal_hook_matched = 0;
static uint32_t opcodedump_internal_hook_captured = 0;
static char opcodedump_internal_hook_last_filename[4096];
static char opcodedump_internal_hook_last_function[1024];
static uint32_t opcodedump_internal_hook_last_op_count = 0;

static zend_op_array *opcodedump_compile_file_hook(zend_file_handle *file_handle, int type);
static void opcodedump_execute_ex_hook(zend_execute_data *execute_data);
static void opcodedump_capture_op_array_now(zend_op_array *op_array);
static int opcodedump_path_matches_capture_target(const char *candidate);
static void inline dasm_zend_class_entry(zval *dst, zend_class_entry *src);



/* {{{ PHP_INI
 */
/* Remove comments and fill if you need to have entries in php.ini
PHP_INI_BEGIN()
    STD_PHP_INI_ENTRY("opcodedump.global_value",      "42", PHP_INI_ALL, OnUpdateLong, global_value, zend_opcodedump_globals, opcodedump_globals)
    STD_PHP_INI_ENTRY("opcodedump.global_string", "foobar", PHP_INI_ALL, OnUpdateString, global_string, zend_opcodedump_globals, opcodedump_globals)
PHP_INI_END()
*/
/* }}} */

/* Remove the following function when you have successfully modified config.m4
   so that your module can be compiled into PHP, it exists only for testing
   purposes. */


void dasm_zend_arg_info(zval * dst, const zend_arg_info *src )
{


	if (src->name == NULL) {
		add_assoc_null(dst, "name");
		add_assoc_long(dst, "name_len", 0);
	} else {
		add_assoc_string(dst, "name", ZSTR_VAL(src->name));
		add_assoc_long(dst, "name_len", ZSTR_LEN(src->name));
	}


	if (src->class_name == NULL) {
		add_assoc_null(dst, ("class_name"));
		add_assoc_long(dst, ("class_name_len"), 0);
	} else {
		add_assoc_string(dst, ("class_name"), ZSTR_VAL(src->class_name));
		add_assoc_long(dst, ("class_name_len"), ZSTR_LEN(src->class_name));
	}

	add_assoc_long(dst, "type", src->type_hint);
	add_assoc_long_ex(dst, ("type_hint"), (sizeof("type_hint")), src->type_hint);
	add_assoc_bool_ex(dst, ("pass_by_reference"), (sizeof("pass_by_reference")), src->pass_by_reference ? 1 : 0);
	add_assoc_bool_ex(dst, ("allow_null"), (sizeof("allow_null")), src->allow_null ? 1 : 0);
	add_assoc_bool_ex(dst, ("is_variadic"), (sizeof("is_variadic")), src->is_variadic ? 1 : 0);
}

/* (removed dasm_zend_uint_array: unused, and `sizeof(src)/sizeof(uint32_t)` computed
 * sizeof(pointer) rather than an element count.) */

static const char *dasm_znode_type_name(zend_uchar type)
{
	switch (type) {
		case IS_CONST:
			return "IS_CONST";
		case IS_TMP_VAR:
			return "IS_TMP_VAR";
		case IS_VAR:
			return "IS_VAR";
		case IS_UNUSED:
			return "IS_UNUSED";
		case IS_CV:
			return "IS_CV";
		default:
			return NULL;
	}
}

static zend_long dasm_literal_index(const zend_op_array *op_array, const zval *literal)
{
	if (op_array == NULL || op_array->literals == NULL || literal == NULL) {
		return -1;
	}

	if (literal < op_array->literals || literal >= (op_array->literals + op_array->last_literal)) {
		return -1;
	}

	return (zend_long) (literal - op_array->literals);
}

static zend_long dasm_normalize_fn_flags(uint32_t fn_flags)
{
	return (zend_long) (fn_flags & ~ZEND_ACC_DONE_PASS_TWO);
}

static int dasm_operand_is_jump_target(zend_uchar opcode, int operand_index)
{
	switch (opcode) {
		case ZEND_JMP:
		case ZEND_FAST_CALL:
			return operand_index == 1;
		case ZEND_JMPZ:
		case ZEND_JMPNZ:
		case ZEND_JMPZNZ:
		case ZEND_JMPZ_EX:
		case ZEND_JMPNZ_EX:
		case ZEND_FE_RESET_R:
		case ZEND_FE_RESET_RW:
		case ZEND_FE_FETCH_R:
		case ZEND_FE_FETCH_RW:
		case ZEND_JMP_SET:
		case ZEND_COALESCE:
		case ZEND_ASSERT_CHECK:
		case ZEND_CATCH:
			return operand_index == 2;
		default:
			return 0;
	}
}

#ifdef PHP_WIN32
#ifndef IC_LOADER_NAME
#define IC_LOADER_NAME     "loader_win_7.1.dll"
#endif
#ifndef IC_KEY_TABLE_RVA
#define IC_KEY_TABLE_RVA   0xB786Cu   /* HIDWORD(xmmword_100B7860): opcode xor key table */
#endif
#ifndef IC_REMAP_JUMPS_RVA
#define IC_REMAP_JUMPS_RVA 0xADC0u    /* sub_1000ADC0: lazy ionCube jump operand remapper */
#endif
#ifndef IC_MAIN_OP_ARRAY_RVA
#define IC_MAIN_OP_ARRAY_RVA 0x68F10u  /* internal ionCube encoded-file compiler, returns zend_op_array* */
#endif
#ifndef IC_EFREE_PATCH_RVA
#define IC_EFREE_PATCH_RVA   0x69265u  /* call efree(module_descriptor) inside sub_10068F10 */
#endif
#define OPCODEDUMP_PATCH_LEN 6
#define OPCODEDUMP_REMAP_PATCH_LEN 8

static unsigned char opcodedump_ic_main_original[OPCODEDUMP_PATCH_LEN];
static void *opcodedump_ic_main_target = NULL;
static void *opcodedump_ic_main_trampoline = NULL;
static int opcodedump_ic_main_hook_installed = 0;

static unsigned char opcodedump_efree_original[OPCODEDUMP_PATCH_LEN];
static void *opcodedump_efree_target = NULL;
static void *opcodedump_efree_trampoline = NULL;
static int opcodedump_efree_hook_installed = 0;

static unsigned char opcodedump_remap_original[OPCODEDUMP_REMAP_PATCH_LEN];
static void *opcodedump_remap_target = NULL;
static void *opcodedump_remap_trampoline = NULL;
static int opcodedump_remap_hook_installed = 0;

#define OPCODEDUMP_REMAP_TRACE_MAX 65536
typedef struct _opcodedump_remap_trace_event {
	uint32_t ctx;
	uint32_t op_array;
	uint32_t opline;
	uint32_t caller;
	uint32_t opcode;
	uint32_t map_a;
	uint32_t map_b;
	uint32_t before_raw;
	uint32_t after_raw;
	int32_t source_index;
	int32_t before_index;
	int32_t after_index;
	uint32_t before_lineno;
	uint32_t after_lineno;
} opcodedump_remap_trace_event;

static opcodedump_remap_trace_event opcodedump_remap_trace[OPCODEDUMP_REMAP_TRACE_MAX];
static uint32_t opcodedump_remap_trace_count = 0;
static uint32_t opcodedump_remap_trace_dropped = 0;
static uintptr_t opcodedump_remap_saved_ctx = 0;
static uintptr_t opcodedump_remap_saved_oa = 0;
static uintptr_t opcodedump_remap_saved_opline = 0;
static uint32_t opcodedump_remap_saved_opcode = 0;
static uint32_t opcodedump_remap_saved_map_a = 0;
static uint32_t opcodedump_remap_saved_map_b = 0;
static uint32_t opcodedump_remap_saved_caller = 0;
static uint32_t opcodedump_remap_saved_before_raw = 0;
static uint32_t opcodedump_remap_saved_before_lineno = 0;
static uint32_t opcodedump_remap_saved_result = 0;

static uintptr_t opcodedump_loader_base_cached = 0;
static int ic_efree_hook_calls = 0;
static int ic_efree_canary_found = 0;
static int ic_efree_step1_called = 0;
static int ic_efree_replace_done = 0;
static int ic_efree_extra_captured = 0;
static int ic_efree_extra_functions = 0;
static uint32_t ic_efree_desc4 = 0;
static uintptr_t ic_efree_desc7 = 0;
static uintptr_t ic_efree_entry_words[8] = {0};
static int ic_efree_in_hook = 0; /* re-entrance guard */
static int opcodedump_install_ic_remap_hook(uintptr_t loader_base);
static zend_long dasm_index_from_address_base(uintptr_t raw, uintptr_t base, uint32_t last);

/* Called from opcodedump_efree_pre_hook (fastcall: ECX=module_desc, EDX=loader_base)
 * BEFORE efree(module_descriptor) so the CE objects are still alive.
 * Iterates the module descriptor's class-entry array, finds null-prefix canary
 * entries (str_lib), calls IC_STEP1 on the real CE to decode its methods,
 * then replaces the empty canary in class_table with the decoded CE. */
static void __fastcall ic_process_module_descriptor(void *module_desc, uintptr_t loader_base)
{
    int *desc;
    int class_count, i;
    void **entries_array;
    HashTable *ct;
    typedef int (__fastcall *ic_step1_fn)(void *);
    ic_step1_fn step1_ce;

    if (!module_desc || !loader_base) return;
    ic_efree_hook_calls++;
    /* Skip recursive calls (IC_STEP1 itself calls efree on decode descriptors) */
    if (ic_efree_in_hook) return;
    ic_efree_in_hook = 1;
    step1_ce = (ic_step1_fn)(loader_base + 0x2C30u); /* IC_STEP1_RVA = sub_10002C30 */

    __try {
        desc = (int *)module_desc;
        {
            int func_count = desc[4];
            void **func_entries = (void **)desc[7];
            int fi;
            if (func_count > 0 && func_count <= 512 && func_entries) {
                for (fi = 0; fi < func_count; fi++) {
                    void **entry;
                    char *name_ptr;
                    zend_op_array *oa;
                    zval fn_zv;
                    zval oa_zv;
                    char key_buf[128];

                    __try { entry = (void **)func_entries[fi]; } __except(EXCEPTION_EXECUTE_HANDLER) { continue; }
                    if (!entry) continue;
                    __try { name_ptr = (char *)entry[1]; } __except(EXCEPTION_EXECUTE_HANDLER) { continue; }
                    if (!name_ptr || name_ptr[0] != '\0') continue;
                    __try { oa = (zend_op_array *)entry[0]; } __except(EXCEPTION_EXECUTE_HANDLER) { continue; }
                    if (!oa || oa->last <= 0 || oa->last > 65536) continue;

                    if (Z_TYPE(opcodedump_extra_function_table) == IS_UNDEF) {
                        array_init(&opcodedump_extra_function_table);
                    }
                    snprintf(key_buf, sizeof(key_buf), "__ic_canary_%d", fi);
                    array_init(&fn_zv);
                    array_init(&oa_zv);
                    __try {
                        dasm_zend_op_array(&oa_zv, oa);
                        add_assoc_zval(&fn_zv, "op_array", &oa_zv);
                        add_assoc_zval_ex(&opcodedump_extra_function_table,
                                          key_buf, strlen(key_buf) + 1, &fn_zv);
                        ic_efree_extra_functions++;
                    } __except(EXCEPTION_EXECUTE_HANDLER) {
                        zval_ptr_dtor(&oa_zv);
                        zval_ptr_dtor(&fn_zv);
                    }
                }
            }
        }

        /* Module descriptor layout from sub_10068A90:
         *   desc[0] (byte offset 0)  = class entry count
         *   desc[3] (byte offset 12) = pointer to array of class-entry pointers
         *   desc[4]/desc[7] are the function entry count/list. */
        class_count = desc[0];
        ic_efree_desc4 = (uint32_t)class_count;
        if (class_count <= 0 || class_count > 256) goto done;

        entries_array = (void **)desc[3];
        ic_efree_desc7 = (uintptr_t)entries_array;
        if (!entries_array) goto done;

        ct = CG(class_table) ? CG(class_table) : EG(class_table);

        for (i = 0; i < class_count; i++) {
            void **entry;
            char *name_ptr;
            char *class_name;
            zend_class_entry *real_ce;
            void *ic_desc;
            zval *z;

            __try { entry = (void **)entries_array[i]; } __except(EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!entry) continue;
            if (i == 0) {
                int wi;
                for (wi = 0; wi < 8; wi++) {
                    __try { ic_efree_entry_words[wi] = (uintptr_t)entry[wi]; }
                    __except(EXCEPTION_EXECUTE_HANDLER) { ic_efree_entry_words[wi] = 0; }
                }
            }

            __try { name_ptr = (char *)entry[1]; } __except(EXCEPTION_EXECUTE_HANDLER) { continue; }
            /* Null-prefix byte marks ionCube canary classes */
            if (!name_ptr || name_ptr[0] != '\0') continue;

            ic_efree_canary_found++;

            __try { real_ce = (zend_class_entry *)entry[0]; } __except(EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (!real_ce) continue;

            if (real_ce->name && zend_hash_num_elements(&real_ce->function_table) > 0) {
                zval class_zv;
                if (Z_TYPE(opcodedump_extra_class_table) == IS_UNDEF) {
                    array_init(&opcodedump_extra_class_table);
                }
                array_init(&class_zv);
                __try {
                    dasm_zend_class_entry(&class_zv, real_ce);
                    add_assoc_zval_ex(&opcodedump_extra_class_table,
                                      ZSTR_VAL(real_ce->name),
                                      ZSTR_LEN(real_ce->name) + 1,
                                      &class_zv);
                    ic_efree_extra_captured++;
                } __except(EXCEPTION_EXECUTE_HANDLER) {
                    zval_ptr_dtor(&class_zv);
                }
            }

            /* ce->traits at byte offset 124 = this[31]: IC decode descriptor.
             * Some canary classes already have a populated function_table here;
             * for lazy classes with a descriptor, ask ionCube to decode first. */
            __try { ic_desc = *(void **)((char *)real_ce + 124); } __except(EXCEPTION_EXECUTE_HANDLER) { ic_desc = NULL; }
            if (ic_desc) {
                ic_efree_step1_called++;
                __try { step1_ce(real_ce); } __except(EXCEPTION_EXECUTE_HANDLER) { continue; }

                if (real_ce->name && zend_hash_num_elements(&real_ce->function_table) > 0) {
                    zval class_zv;
                    if (Z_TYPE(opcodedump_extra_class_table) == IS_UNDEF) {
                        array_init(&opcodedump_extra_class_table);
                    }
                    array_init(&class_zv);
                    __try {
                        dasm_zend_class_entry(&class_zv, real_ce);
                        add_assoc_zval_ex(&opcodedump_extra_class_table,
                                          ZSTR_VAL(real_ce->name),
                                          ZSTR_LEN(real_ce->name) + 1,
                                          &class_zv);
                        ic_efree_extra_captured++;
                    } __except(EXCEPTION_EXECUTE_HANDLER) {
                        zval_ptr_dtor(&class_zv);
                    }
                }
            }

            /* Find the actual class name (skip the null-prefix byte) */
            class_name = name_ptr + 1;
            if (!class_name[0]) continue;

            /* Replace the empty canary in class_table with the decoded real CE */
            if (ct) {
                size_t cn_len = strlen(class_name);
                __try {
                    z = zend_hash_str_find(ct, class_name, cn_len);
                    if (z) {
                        Z_PTR_P(z) = real_ce;
                        ic_efree_replace_done++;
                    }
                } __except(EXCEPTION_EXECUTE_HANDLER) {}
            }
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
done:
    ic_efree_in_hook = 0;
}

static void opcodedump_capture_internal_return(zend_op_array *op_array)
{
	int should_capture = 0;
	opcodedump_internal_hook_seen++;
	if (op_array) {
		opcodedump_internal_hook_last_op_count = op_array->last;
		if (op_array->filename) {
			snprintf(opcodedump_internal_hook_last_filename,
			         sizeof(opcodedump_internal_hook_last_filename),
			         "%s", ZSTR_VAL(op_array->filename));
		}
		if (op_array->function_name) {
			snprintf(opcodedump_internal_hook_last_function,
			         sizeof(opcodedump_internal_hook_last_function),
			         "%s", ZSTR_VAL(op_array->function_name));
		} else {
			snprintf(opcodedump_internal_hook_last_function,
			         sizeof(opcodedump_internal_hook_last_function), "%s", "{main}");
		}
	}
	if (!op_array) {
		return;
	}
	if (op_array->filename) {
		should_capture = opcodedump_path_matches_capture_target(ZSTR_VAL(op_array->filename));
	}
	if (!should_capture && op_array->function_name == NULL) {
		char target[4096];
		DWORD n = GetEnvironmentVariableA("OPCODEDUMP_CAPTURE_FILE", target, sizeof(target));
		should_capture = n > 0 && n < sizeof(target) && target[0] != '\0';
	}
	if (!should_capture) return;

	opcodedump_internal_hook_matched++;
	opcodedump_capture_op_array_now(op_array);
	if (opcodedump_captured_op_array_valid) {
		opcodedump_internal_hook_captured++;
	}
}

static uint32_t opcodedump_remap_operand_raw(zend_op *opline, uint32_t opcode)
{
	if (opline == NULL) {
		return 0;
	}
	if (opcode == ZEND_JMP) {
		return (uint32_t)(uintptr_t)opline->op1.jmp_addr;
	}
	switch ((zend_uchar)opcode) {
		case ZEND_JMPZ:
		case ZEND_JMPNZ:
		case ZEND_JMPZNZ:
		case ZEND_JMPZ_EX:
		case ZEND_JMPNZ_EX:
		case 0x98:
			return (uint32_t)(uintptr_t)opline->op2.jmp_addr;
		default:
			return 0;
	}
}

static int32_t opcodedump_remap_operand_index(zend_op_array *op_array, uint32_t raw)
{
	if (op_array == NULL || op_array->opcodes == NULL) {
		return -1;
	}
	return (int32_t)dasm_index_from_address_base((uintptr_t)raw, (uintptr_t)op_array->opcodes, op_array->last);
}

static void __cdecl opcodedump_remap_trace_capture_before(zend_op_array *op_array, zend_op *opline, uint32_t opcode)
{
	opcodedump_remap_saved_before_raw = opcodedump_remap_operand_raw(opline, opcode);
	opcodedump_remap_saved_before_lineno = opline ? opline->lineno : 0;
}

static void __cdecl opcodedump_remap_trace_record_after(void *ctx, zend_op_array *op_array, zend_op *opline, uint32_t opcode, uint32_t map_a, uint32_t map_b, uint32_t caller)
{
	opcodedump_remap_trace_event *ev;
	uint32_t after_raw;

	if (opcodedump_remap_trace_count >= OPCODEDUMP_REMAP_TRACE_MAX) {
		opcodedump_remap_trace_dropped++;
		return;
	}

	after_raw = opcodedump_remap_operand_raw(opline, opcode);
	ev = &opcodedump_remap_trace[opcodedump_remap_trace_count++];
	ev->ctx = (uint32_t)(uintptr_t)ctx;
	ev->op_array = (uint32_t)(uintptr_t)op_array;
	ev->opline = (uint32_t)(uintptr_t)opline;
	ev->caller = caller;
	ev->opcode = opcode;
	ev->map_a = map_a;
	ev->map_b = map_b;
	ev->before_raw = opcodedump_remap_saved_before_raw;
	ev->after_raw = after_raw;
	ev->source_index = opcodedump_remap_operand_index(op_array, (uint32_t)(uintptr_t)opline);
	ev->before_index = opcodedump_remap_operand_index(op_array, opcodedump_remap_saved_before_raw);
	ev->after_index = opcodedump_remap_operand_index(op_array, after_raw);
	ev->before_lineno = opcodedump_remap_saved_before_lineno;
	ev->after_lineno = opline ? opline->lineno : 0;
}

__declspec(naked) static void opcodedump_ic_remap_hook(void)
{
	__asm {
		mov  [opcodedump_remap_saved_ctx], ecx
		mov  [opcodedump_remap_saved_oa], edx
		mov  eax, [esp+4]
		mov  [opcodedump_remap_saved_opline], eax
		mov  eax, [esp+8]
		mov  [opcodedump_remap_saved_opcode], eax
		mov  eax, [esp+0Ch]
		mov  [opcodedump_remap_saved_map_a], eax
		mov  eax, [esp+10h]
		mov  [opcodedump_remap_saved_map_b], eax
		mov  eax, [esp]
		mov  [opcodedump_remap_saved_caller], eax

		pushfd
		pushad
		push dword ptr [opcodedump_remap_saved_opcode]
		push dword ptr [opcodedump_remap_saved_opline]
		push dword ptr [opcodedump_remap_saved_oa]
		call opcodedump_remap_trace_capture_before
		add  esp, 0Ch
		popad
		popfd

		push dword ptr [opcodedump_remap_saved_map_b]
		push dword ptr [opcodedump_remap_saved_map_a]
		push dword ptr [opcodedump_remap_saved_opcode]
		push dword ptr [opcodedump_remap_saved_opline]
		mov  ecx, [opcodedump_remap_saved_ctx]
		mov  edx, [opcodedump_remap_saved_oa]
		call dword ptr [opcodedump_remap_trampoline]
		add  esp, 10h
		mov  [opcodedump_remap_saved_result], eax

		pushfd
		pushad
		push dword ptr [opcodedump_remap_saved_caller]
		push dword ptr [opcodedump_remap_saved_map_b]
		push dword ptr [opcodedump_remap_saved_map_a]
		push dword ptr [opcodedump_remap_saved_opcode]
		push dword ptr [opcodedump_remap_saved_opline]
		push dword ptr [opcodedump_remap_saved_oa]
		push dword ptr [opcodedump_remap_saved_ctx]
		call opcodedump_remap_trace_record_after
		add  esp, 1Ch
		popad
		popfd

		mov  eax, [opcodedump_remap_saved_result]
		ret
	}
}

__declspec(naked) static void opcodedump_ic_main_hook(void)
{
	__asm {
		call dword ptr [opcodedump_ic_main_trampoline]
		push eax
		push eax
		call opcodedump_capture_internal_return
		add esp, 4
		pop eax
		ret
	}
}

/* Replaces the 6-byte `call [efree_iat]` at IC_EFREE_PATCH_RVA.
 * On entry ECX = module_descriptor (set by the `mov ecx, esi` just before).
 * Saves ECX, calls ic_process_module_descriptor(ECX, loader_base), restores ECX,
 * then jumps to the trampoline which executes the original efree call and
 * jumps back to the instruction after the patched site. */
__declspec(naked) static void opcodedump_efree_pre_hook(void)
{
	__asm {
		push ecx
		mov  edx, DWORD PTR [opcodedump_loader_base_cached]
		call ic_process_module_descriptor
		pop  ecx
		jmp  DWORD PTR [opcodedump_efree_trampoline]
	}
}

static int opcodedump_install_ic_main_hook(void)
{
	HMODULE hLoader;
	unsigned char *target;
	unsigned char *trampoline;
	DWORD old_protect;
	DWORD tmp_protect;
	intptr_t rel;

	if (opcodedump_ic_main_hook_installed) return 1;

	hLoader = GetModuleHandleA(IC_LOADER_NAME);
	if (!hLoader) return 0;

	target = (unsigned char *)((uintptr_t)hLoader + IC_MAIN_OP_ARRAY_RVA);
	trampoline = (unsigned char *)VirtualAlloc(NULL, OPCODEDUMP_PATCH_LEN + 5,
		MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!trampoline) return 0;

	memcpy(opcodedump_ic_main_original, target, OPCODEDUMP_PATCH_LEN);
	memcpy(trampoline, target, OPCODEDUMP_PATCH_LEN);
	trampoline[OPCODEDUMP_PATCH_LEN] = 0xE9;
	rel = (intptr_t)(target + OPCODEDUMP_PATCH_LEN) -
	      (intptr_t)(trampoline + OPCODEDUMP_PATCH_LEN + 5);
	memcpy(trampoline + OPCODEDUMP_PATCH_LEN + 1, &rel, 4);

	if (!VirtualProtect(target, OPCODEDUMP_PATCH_LEN, PAGE_EXECUTE_READWRITE, &old_protect)) {
		VirtualFree(trampoline, 0, MEM_RELEASE);
		return 0;
	}
	target[0] = 0xE9;
	rel = (intptr_t)opcodedump_ic_main_hook - (intptr_t)(target + 5);
	memcpy(target + 1, &rel, 4);
	target[5] = 0x90;
	FlushInstructionCache(GetCurrentProcess(), target, OPCODEDUMP_PATCH_LEN);
	VirtualProtect(target, OPCODEDUMP_PATCH_LEN, old_protect, &tmp_protect);

	opcodedump_ic_main_target = target;
	opcodedump_ic_main_trampoline = trampoline;
	opcodedump_ic_main_hook_installed = 1;

	/* Save loader base for ic_process_module_descriptor */
	opcodedump_loader_base_cached = (uintptr_t)hLoader;
	opcodedump_install_ic_remap_hook(opcodedump_loader_base_cached);

	/* Install the descriptor hook only when explicitly requested. It touches
	 * loader-private transient data and is kept opt-in while we harden it. */
	if (GetEnvironmentVariableA("OPCODEDUMP_CAPTURE_DESCRIPTOR", NULL, 0) > 0) {
		unsigned char *etarget = (unsigned char *)((uintptr_t)hLoader + IC_EFREE_PATCH_RVA);
		unsigned char *etramp  = (unsigned char *)VirtualAlloc(NULL, OPCODEDUMP_PATCH_LEN + 5,
			MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
		if (etramp) {
			/* Trampoline: original 6 bytes (call [efree_iat]) + jmp back to etarget+6 */
			memcpy(opcodedump_efree_original, etarget, OPCODEDUMP_PATCH_LEN);
			memcpy(etramp, etarget, OPCODEDUMP_PATCH_LEN);
			etramp[OPCODEDUMP_PATCH_LEN] = 0xE9;
			rel = (intptr_t)(etarget + OPCODEDUMP_PATCH_LEN) -
			      (intptr_t)(etramp  + OPCODEDUMP_PATCH_LEN + 5);
			memcpy(etramp + OPCODEDUMP_PATCH_LEN + 1, &rel, 4);

			if (VirtualProtect(etarget, OPCODEDUMP_PATCH_LEN, PAGE_EXECUTE_READWRITE, &old_protect)) {
				/* Patch: jmp opcodedump_efree_pre_hook + nop */
				etarget[0] = 0xE9;
				rel = (intptr_t)opcodedump_efree_pre_hook - (intptr_t)(etarget + 5);
				memcpy(etarget + 1, &rel, 4);
				etarget[5] = 0x90;
				FlushInstructionCache(GetCurrentProcess(), etarget, OPCODEDUMP_PATCH_LEN);
				VirtualProtect(etarget, OPCODEDUMP_PATCH_LEN, old_protect, &tmp_protect);
				opcodedump_efree_target     = etarget;
				opcodedump_efree_trampoline = etramp;
				opcodedump_efree_hook_installed = 1;
			} else {
				VirtualFree(etramp, 0, MEM_RELEASE);
			}
		}
	} /* end optional descriptor hook installation */

	return 1;
}

static int opcodedump_install_ic_remap_hook(uintptr_t loader_base)
{
	unsigned char *target;
	unsigned char *trampoline;
	DWORD old_protect;
	DWORD tmp_protect;
	intptr_t rel;
	int i;

	if (opcodedump_remap_hook_installed) return 1;
	if (!loader_base) return 0;
	if (GetEnvironmentVariableA("OPCODEDUMP_TRACE_REMAP", NULL, 0) <= 0) return 0;

	target = (unsigned char *)(loader_base + IC_REMAP_JUMPS_RVA);
	trampoline = (unsigned char *)VirtualAlloc(NULL, OPCODEDUMP_REMAP_PATCH_LEN + 5,
		MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!trampoline) return 0;

	memcpy(opcodedump_remap_original, target, OPCODEDUMP_REMAP_PATCH_LEN);
	memcpy(trampoline, target, OPCODEDUMP_REMAP_PATCH_LEN);
	trampoline[OPCODEDUMP_REMAP_PATCH_LEN] = 0xE9;
	rel = (intptr_t)(target + OPCODEDUMP_REMAP_PATCH_LEN) -
	      (intptr_t)(trampoline + OPCODEDUMP_REMAP_PATCH_LEN + 5);
	memcpy(trampoline + OPCODEDUMP_REMAP_PATCH_LEN + 1, &rel, 4);

	if (!VirtualProtect(target, OPCODEDUMP_REMAP_PATCH_LEN, PAGE_EXECUTE_READWRITE, &old_protect)) {
		VirtualFree(trampoline, 0, MEM_RELEASE);
		return 0;
	}
	target[0] = 0xE9;
	rel = (intptr_t)opcodedump_ic_remap_hook - (intptr_t)(target + 5);
	memcpy(target + 1, &rel, 4);
	for (i = 5; i < OPCODEDUMP_REMAP_PATCH_LEN; ++i) {
		target[i] = 0x90;
	}
	FlushInstructionCache(GetCurrentProcess(), target, OPCODEDUMP_REMAP_PATCH_LEN);
	VirtualProtect(target, OPCODEDUMP_REMAP_PATCH_LEN, old_protect, &tmp_protect);

	opcodedump_remap_target = target;
	opcodedump_remap_trampoline = trampoline;
	opcodedump_remap_hook_installed = 1;
	return 1;
}

static void opcodedump_uninstall_ic_main_hook(void)
{
	DWORD old_protect;
	DWORD tmp_protect;

	if (!opcodedump_ic_main_hook_installed || !opcodedump_ic_main_target) return;

	if (opcodedump_remap_hook_installed && opcodedump_remap_target) {
		if (VirtualProtect(opcodedump_remap_target, OPCODEDUMP_REMAP_PATCH_LEN,
			PAGE_EXECUTE_READWRITE, &old_protect)) {
			memcpy(opcodedump_remap_target, opcodedump_remap_original, OPCODEDUMP_REMAP_PATCH_LEN);
			FlushInstructionCache(GetCurrentProcess(), opcodedump_remap_target, OPCODEDUMP_REMAP_PATCH_LEN);
			VirtualProtect(opcodedump_remap_target, OPCODEDUMP_REMAP_PATCH_LEN, old_protect, &tmp_protect);
		}
		if (opcodedump_remap_trampoline) {
			VirtualFree(opcodedump_remap_trampoline, 0, MEM_RELEASE);
		}
		opcodedump_remap_target = NULL;
		opcodedump_remap_trampoline = NULL;
		opcodedump_remap_hook_installed = 0;
	}

	if (VirtualProtect(opcodedump_ic_main_target, OPCODEDUMP_PATCH_LEN,
		PAGE_EXECUTE_READWRITE, &old_protect)) {
		memcpy(opcodedump_ic_main_target, opcodedump_ic_main_original, OPCODEDUMP_PATCH_LEN);
		FlushInstructionCache(GetCurrentProcess(), opcodedump_ic_main_target, OPCODEDUMP_PATCH_LEN);
		VirtualProtect(opcodedump_ic_main_target, OPCODEDUMP_PATCH_LEN, old_protect, &tmp_protect);
	}

	if (opcodedump_ic_main_trampoline) {
		VirtualFree(opcodedump_ic_main_trampoline, 0, MEM_RELEASE);
	}
	opcodedump_ic_main_target = NULL;
	opcodedump_ic_main_trampoline = NULL;
	opcodedump_ic_main_hook_installed = 0;

	/* Restore efree pre-hook */
	if (opcodedump_efree_hook_installed && opcodedump_efree_target) {
		if (VirtualProtect(opcodedump_efree_target, OPCODEDUMP_PATCH_LEN,
			PAGE_EXECUTE_READWRITE, &old_protect)) {
			memcpy(opcodedump_efree_target, opcodedump_efree_original, OPCODEDUMP_PATCH_LEN);
			FlushInstructionCache(GetCurrentProcess(), opcodedump_efree_target, OPCODEDUMP_PATCH_LEN);
			VirtualProtect(opcodedump_efree_target, OPCODEDUMP_PATCH_LEN, old_protect, &tmp_protect);
		}
		if (opcodedump_efree_trampoline) {
			VirtualFree(opcodedump_efree_trampoline, 0, MEM_RELEASE);
		}
		opcodedump_efree_target     = NULL;
		opcodedump_efree_trampoline = NULL;
		opcodedump_efree_hook_installed = 0;
	}
}
static void *ic_lookup_desc(const zend_op_array *op_array);
static int dasm_ic_committed_readable_ptr(const void *ptr);
static int dasm_ic_key_material_for_index(const zend_op_array *op_array, zend_long op_index, zend_uchar *key_byte_out, uint32_t *key_dword_out);
static void ic_decode_lazy_int_constants(zend_op_array *oa);
#endif

static zend_long dasm_index_from_address_base(uintptr_t raw, uintptr_t base, uint32_t last)
{
	uintptr_t size;

	if (base == 0 || raw < base || last == 0) {
		return -1;
	}

	size = (uintptr_t) last * sizeof(zend_op);
	if (raw >= base + size || ((raw - base) % sizeof(zend_op)) != 0) {
		return -1;
	}

	return (zend_long) ((raw - base) / sizeof(zend_op));
}

/*
 * ionCube does NOT obfuscate jump targets: its protection layers (opcodes-pointer
 * hiding, per-opcode byte XOR, per-IS_CONST-operand value XOR) never touch a jump
 * operand, so jmp_addr is the genuine target produced by the Zend compiler's
 * pass_two. The target is recovered exactly by converting the pointer (32-bit) or
 * relative offset (64-bit) back to an opline index -- no heuristic is involved.
 */
typedef struct _dasm_jump_target_info {
	zend_long target_index;
	zend_long raw_target_index;
	const char *source;
	uintptr_t raw_operand;
#ifdef PHP_WIN32
	int has_ic_desc;
	zend_long op_index;
	uint32_t ic_flag;
	zend_uchar ic_key_byte;
	uint32_t ic_key_dword;
#endif
} dasm_jump_target_info;

static void dasm_compute_jump_target_info(dasm_jump_target_info *info, const zend_op_array *op_array, const zend_op *opline, zend_uchar opcode, int operand_index, znode_op operand)
{
	zend_long current_index;

	memset(info, 0, sizeof(*info));
	info->target_index = -1;
	info->raw_target_index = -1;
	info->source = "none";
	info->raw_operand = (uintptr_t) operand.var;
#ifdef PHP_WIN32
	info->op_index = -1;
#endif

	if (op_array == NULL || op_array->opcodes == NULL || !dasm_operand_is_jump_target(opcode, operand_index)) {
		return;
	}

	current_index = (opline != NULL) ? (zend_long) (opline - op_array->opcodes) : -1;
#ifdef PHP_WIN32
	info->op_index = current_index;
#endif

#if ZEND_USE_ABS_JMP_ADDR
	info->raw_operand = (uintptr_t) operand.jmp_addr;
	info->raw_target_index = dasm_index_from_address_base((uintptr_t) operand.jmp_addr, (uintptr_t) op_array->opcodes, op_array->last);
	info->target_index = info->raw_target_index;
	if (info->raw_target_index >= 0) {
		info->source = "abs_ptr-opcodes_base";
	}
#else
	/* 64-bit: jmp_offset is a byte offset relative to the *opline*, not to the
	 * (stack-copied) znode_op argument. */
	info->raw_operand = (uintptr_t) operand.jmp_offset;
	if (opline != NULL) {
		const zend_op *target = (const zend_op *) ((const char *) opline + (int32_t) operand.jmp_offset);
		if (target >= op_array->opcodes && target < (op_array->opcodes + op_array->last)) {
			info->raw_target_index = (zend_long) (target - op_array->opcodes);
			info->target_index = info->raw_target_index;
			info->source = "relative_offset-from_opline";
		}
	}
#endif

#ifdef PHP_WIN32
	__try {
		const uint32_t *desc = (const uint32_t *) ic_lookup_desc(op_array);
		if (desc && dasm_ic_committed_readable_ptr(desc)) {
			const uint8_t *flags = (const uint8_t *) (uintptr_t) desc[4];
			info->has_ic_desc = 1;
			if (current_index >= 0 && flags && dasm_ic_committed_readable_ptr(flags + current_index)) {
				info->ic_flag = flags[current_index];
			}
			dasm_ic_key_material_for_index(op_array, current_index, &info->ic_key_byte, &info->ic_key_dword);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
	}
#endif
}

static zend_long dasm_jump_target_index(const zend_op_array *op_array, const zend_op *opline, zend_uchar opcode, int operand_index, znode_op operand)
{
	dasm_jump_target_info info;

	dasm_compute_jump_target_info(&info, op_array, opline, opcode, operand_index, operand);
	return info.target_index;
}

static zend_long dasm_operand_value(const zend_op_array *op_array, const zend_op *opline, zend_uchar opcode, int operand_index, zend_uchar type, znode_op operand, zend_long constant_index)
{
	zend_long jump_target;

	jump_target = dasm_jump_target_index(op_array, opline, opcode, operand_index, operand);
	if (jump_target >= 0) {
		return jump_target;
	}

	if (type == IS_CONST && constant_index >= 0) {
		return constant_index;
	}

	/* Report the raw znode value unchanged. Even for IS_UNUSED operands it can be
	 * meaningful (e.g. the argument number in ZEND_SEND_* / ZEND_RECV*, BRK/CONT
	 * nesting), so it must not be normalised away. */
	return (zend_long) operand.var;
}

static void dasm_add_jump_target_meta(zval *dst, const char *prefix, const zend_op_array *op_array, const zend_op *opline, zend_uchar opcode, int operand_index, znode_op operand)
{
	dasm_jump_target_info info;
	char key[96];

	dasm_compute_jump_target_info(&info, op_array, opline, opcode, operand_index, operand);
	if (info.target_index < 0 && info.raw_target_index < 0) {
		return;
	}

	snprintf(key, sizeof(key), "%s.jump_target", prefix);
	add_assoc_long_ex(dst, key, strlen(key) + 1, info.target_index);
	snprintf(key, sizeof(key), "%s.jump_target_raw", prefix);
	add_assoc_long_ex(dst, key, strlen(key) + 1, info.raw_target_index);
	snprintf(key, sizeof(key), "%s.jump_target_source", prefix);
	add_assoc_string_ex(dst, key, strlen(key) + 1, (char *) info.source);
	snprintf(key, sizeof(key), "%s.raw_u32", prefix);
	add_assoc_long_ex(dst, key, strlen(key) + 1, (zend_long) (uint32_t) info.raw_operand);

#ifdef PHP_WIN32
	snprintf(key, sizeof(key), "%s.ioncube_has_desc", prefix);
	add_assoc_bool_ex(dst, key, strlen(key) + 1, info.has_ic_desc);
	if (info.has_ic_desc) {
		snprintf(key, sizeof(key), "%s.ioncube_flag", prefix);
		add_assoc_long_ex(dst, key, strlen(key) + 1, info.ic_flag);
		snprintf(key, sizeof(key), "%s.ioncube_key_byte", prefix);
		add_assoc_long_ex(dst, key, strlen(key) + 1, info.ic_key_byte);
		snprintf(key, sizeof(key), "%s.ioncube_key_dword", prefix);
		add_assoc_long_ex(dst, key, strlen(key) + 1, info.ic_key_dword);
	}
#endif
}

static void dasm_add_literal(zval *dst, const char *key, const zend_op_array *op_array, zend_uchar type, znode_op operand)
{
	zend_long literal_index;
	zval literal;

	if (type != IS_CONST || operand.zv == NULL) {
		return;
	}

	literal_index = dasm_literal_index(op_array, operand.zv);
	if (literal_index < 0) {
		return;
	}

	ZVAL_DUP(&literal, operand.zv);
	add_assoc_zval(dst, key, &literal);
}

/*
 * Resolve the name of a compiled variable (IS_CV operand).
 *
 * After pass_two an IS_CV operand holds the byte offset of the variable's slot in
 * the call frame, i.e. ZEND_CALL_VAR_NUM(NULL, n) = (ZEND_CALL_FRAME_SLOT + n) * sizeof(zval).
 * The variable index n is therefore recovered exactly, and the name is vars[n].
 * Nothing is guessed from the operands in use (no "smallest CV seen" base).
 */
static void dasm_add_cv_name(zval *dst, const char *key, const zend_op_array *op_array, zend_uchar type, znode_op operand)
{
	uint32_t slot;
	const char *name = NULL;
	size_t name_len = 0;

	if (type != IS_CV || op_array == NULL || op_array->vars == NULL || op_array->last_var == 0) {
		return;
	}

	slot = operand.var / (uint32_t) sizeof(zval);
	if (operand.var % sizeof(zval) != 0 || slot < (uint32_t) ZEND_CALL_FRAME_SLOT) {
		return;
	}
	slot -= (uint32_t) ZEND_CALL_FRAME_SLOT;
	if (slot >= (uint32_t) op_array->last_var) {
		return;
	}

#ifdef PHP_WIN32
	__try {
		zend_string *var_name = op_array->vars[slot];
		if (var_name != NULL) {
			name = ZSTR_VAL(var_name);
			name_len = ZSTR_LEN(var_name);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		name = NULL;
		name_len = 0;
	}
#else
	if (op_array->vars[slot] != NULL) {
		name = ZSTR_VAL(op_array->vars[slot]);
		name_len = ZSTR_LEN(op_array->vars[slot]);
	}
#endif

	if (name != NULL) {
		add_assoc_stringl(dst, key, (char *) name, name_len);
	}
}

#ifdef PHP_WIN32
#ifndef IC_LOADER_NAME
#define IC_LOADER_NAME     "loader_win_7.1.dll"
#endif
#ifndef IC_KEY_TABLE_RVA
#define IC_KEY_TABLE_RVA   0xB786Cu   /* HIDWORD(xmmword_100B7860): opcode xor key table */
#endif
#ifndef IC_REMAP_JUMPS_RVA
#define IC_REMAP_JUMPS_RVA 0xADC0u    /* sub_1000ADC0: lazy ionCube jump operand remapper */
#endif
#define IC_DESC_MAP_MAX    4096

static const zend_op_array *ic_desc_map_oa[IC_DESC_MAP_MAX];
static void *ic_desc_map_desc[IC_DESC_MAP_MAX];
static uint32_t ic_desc_map_count = 0;

static void ic_remember_desc(const zend_op_array *op_array, void *desc)
{
	uint32_t i;

	if (op_array == NULL || desc == NULL) {
		return;
	}

	for (i = 0; i < ic_desc_map_count; ++i) {
		if (ic_desc_map_oa[i] == op_array) {
			ic_desc_map_desc[i] = desc;
			return;
		}
	}

	if (ic_desc_map_count < IC_DESC_MAP_MAX) {
		ic_desc_map_oa[ic_desc_map_count] = op_array;
		ic_desc_map_desc[ic_desc_map_count] = desc;
		ic_desc_map_count++;
	}
}

static void *ic_lookup_desc(const zend_op_array *op_array)
{
	uint32_t i;

	if (op_array == NULL) {
		return NULL;
	}
	if (op_array->reserved[3] != NULL) {
		return op_array->reserved[3];
	}

	for (i = 0; i < ic_desc_map_count; ++i) {
		if (ic_desc_map_oa[i] == op_array) {
			return ic_desc_map_desc[i];
		}
	}

	return NULL;
}

static int dasm_ic_committed_readable_ptr(const void *ptr)
{
	MEMORY_BASIC_INFORMATION mbi;
	if (ptr == NULL || !VirtualQuery(ptr, &mbi, sizeof(mbi))) {
		return 0;
	}
	if (mbi.State != MEM_COMMIT || mbi.Protect == PAGE_NOACCESS || mbi.Protect == PAGE_EXECUTE) {
		return 0;
	}
	return 1;
}

static int dasm_ic_key_material_for_index(const zend_op_array *op_array, zend_long op_index, zend_uchar *key_byte_out, uint32_t *key_dword_out)
{
	HMODULE hLoader;
	uint32_t key_table;
	const uint32_t *desc;
	void *desc_ptr;
	uint32_t key_index;
	uintptr_t key_entry_addr;
	const uint8_t *key_stream;
	const uint32_t *key_stream32;

	if (key_byte_out != NULL) {
		*key_byte_out = 0;
	}
	if (key_dword_out != NULL) {
		*key_dword_out = 0;
	}

	if (op_array == NULL || op_index < 0 || op_index >= (zend_long) op_array->last) {
		return 0;
	}

	hLoader = GetModuleHandleA(IC_LOADER_NAME);
	if (!hLoader || !dasm_ic_committed_readable_ptr((const void *) ((uintptr_t) hLoader + IC_KEY_TABLE_RVA))) {
		return 0;
	}

	desc_ptr = ic_lookup_desc(op_array);
	desc = (const uint32_t *) desc_ptr;
	if (!dasm_ic_committed_readable_ptr(desc)) {
		return 0;
	}

	key_table = *(const uint32_t *) ((uintptr_t) hLoader + IC_KEY_TABLE_RVA);
	key_index = desc[1];
	if (key_table == 0 || key_index == 0xFFFFFFFFu || key_index > 4096) {
		return 0;
	}

	key_entry_addr = (uintptr_t) key_table + (uintptr_t) key_index * sizeof(uint32_t);
	if (!dasm_ic_committed_readable_ptr((const void *) key_entry_addr)) {
		return 0;
	}

	key_stream = *(const uint8_t * const *) key_entry_addr;
	if (!dasm_ic_committed_readable_ptr(key_stream + op_index)) {
		return 0;
	}
	key_stream32 = (const uint32_t *) key_stream;
	if (!dasm_ic_committed_readable_ptr(key_stream32 + op_index)) {
		return 0;
	}

	if (key_byte_out != NULL) {
		*key_byte_out = key_stream[op_index];
	}
	if (key_dword_out != NULL) {
		*key_dword_out = key_stream32[op_index];
	}
	return 1;
}

static zend_uchar dasm_ic_display_opcode(const zend_op_array *op_array, const zend_op *opline, zend_uchar opcode)
{
	zend_uchar decoded = opcode;

	if (op_array == NULL || opline == NULL || op_array->opcodes == NULL) {
		return opcode;
	}

	__try {
		zend_long op_index = (zend_long) (opline - op_array->opcodes);
		zend_uchar key_byte = 0;

		if (op_index < 0 || op_index >= (zend_long) op_array->last) {
			return opcode;
		}

		if (!dasm_ic_key_material_for_index(op_array, op_index, &key_byte, NULL)) {
			return opcode;
		}

		decoded = (zend_uchar) (opcode ^ key_byte);
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		decoded = opcode;
	}

	return decoded;
}

/*
 * ionCube stores jump operands biased and lets the loader's lazy handler
 * (sub_1000ADC0) restore the real target the first time the jump executes.
 * A static dump therefore MUST run the same remap, otherwise every not-yet-
 * executed jump points a few oplines past its real target. Enabled by
 * default; set OPCODEDUMP_IC_REMAP_JUMPS=0 only to inspect the raw operands.
 */
static int ic_jump_remap_enabled(void)
{
	char value[16];
	DWORD n = GetEnvironmentVariableA("OPCODEDUMP_IC_REMAP_JUMPS", value, sizeof(value));

	if (n == 0) {
		return 1;
	}
	if (n >= sizeof(value)) {
		return 0;
	}
	if (value[0] == '0' || value[0] == 'n' || value[0] == 'N') {
		return 0;
	}
	return 1;
}

static int ic_opcode_is_remappable_jump(zend_uchar opcode)
{
	switch (opcode) {
		case ZEND_JMP:
		case ZEND_JMPZ:
		case ZEND_JMPNZ:
		case ZEND_JMPZNZ:
		case ZEND_JMPZ_EX:
		case ZEND_JMPNZ_EX:
#ifdef ZEND_FE_FREE
		case ZEND_FE_FREE:
#endif
			return 1;
		default:
			return opcode == 0x98;
	}
}

static int ic_read_u32_ptr(uint32_t ptr, uint32_t *out)
{
	if (ptr == 0 || out == NULL || !dasm_ic_committed_readable_ptr((const void *) (uintptr_t) ptr)) {
		return 0;
	}
	__try {
		*out = *(const uint32_t *) (uintptr_t) ptr;
		return 1;
	} __except(EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}

static int ic_read_u32_array(uint32_t ptr, uint32_t index, uint32_t *out)
{
	uintptr_t addr = (uintptr_t) ptr + ((uintptr_t) index * sizeof(uint32_t));
	if (ptr == 0 || out == NULL || !dasm_ic_committed_readable_ptr((const void *) addr)) {
		return 0;
	}
	__try {
		*out = *(const uint32_t *) addr;
		return 1;
	} __except(EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}

static void ic_add_descriptor_debug(zval *dst, const zend_op_array *op_array)
{
	const uint32_t *desc;
	zval words;
	zval map_a;
	zval map_b;
	uint32_t i;

	if (dst == NULL || op_array == NULL || op_array->last <= 0 || op_array->last >= 65536) {
		return;
	}

	desc = (const uint32_t *) ic_lookup_desc(op_array);
	if (!dasm_ic_committed_readable_ptr(desc)) {
		return;
	}

	array_init(&words);
	for (i = 0; i < 40; ++i) {
		uint32_t value = 0;
		__try {
			value = desc[i];
			add_next_index_long(&words, (zend_long) value);
		} __except(EXCEPTION_EXECUTE_HANDLER) {
			add_next_index_null(&words);
		}
	}
	add_assoc_zval_ex(dst, "ioncube_desc_words", sizeof("ioncube_desc_words"), &words);

	if (desc[25] && dasm_ic_committed_readable_ptr((const void *) (uintptr_t) desc[25])) {
		array_init(&map_a);
		for (i = 0; i < op_array->last; ++i) {
			uint32_t value = 0;
			if (ic_read_u32_array(desc[25], i, &value)) {
				add_next_index_long(&map_a, (zend_long) value);
			} else {
				add_next_index_null(&map_a);
			}
		}
		add_assoc_zval_ex(dst, "ioncube_jump_map_a", sizeof("ioncube_jump_map_a"), &map_a);
	}

	if (desc[26] && dasm_ic_committed_readable_ptr((const void *) (uintptr_t) desc[26])) {
		array_init(&map_b);
		for (i = 0; i < op_array->last; ++i) {
			uint32_t value = 0;
			if (ic_read_u32_array(desc[26], i, &value)) {
				add_next_index_long(&map_b, (zend_long) value);
			} else {
				add_next_index_null(&map_b);
			}
		}
		add_assoc_zval_ex(dst, "ioncube_jump_map_b", sizeof("ioncube_jump_map_b"), &map_b);
	}
}

static int ic_remap_one_jump_operand(zend_op_array *op_array, zend_op *opline, zend_uchar opcode, const uint32_t *desc)
{
	uint32_t *operand_slot;
	uint32_t target;
	uint32_t base;
	uint32_t adjusted_current;
	uint32_t range_start;
	uint32_t range_end;
	uint32_t candidate;
	uint32_t map_a;
	uint32_t map_b;
	uint32_t current_index;
	uint32_t last_index;
	uint32_t current_delta = 0;
	uint32_t end_delta = 0;
	uint32_t candidate_delta = 0;
	uint32_t c0, c4, c8, c12, c16, c20, c24, c28;
	uint32_t sum;
	uint32_t den;
	uint32_t rnd;
	int32_t span_ops;
	int32_t step;
	int32_t underflow_steps;

	if (op_array == NULL || opline == NULL || desc == NULL ||
	    op_array->opcodes == NULL || op_array->last <= 0) {
		return 0;
	}
	if ((opline->lineno & 0x200000u) != 0) {
		return 0;
	}

	if (opcode == ZEND_JMP) {
		operand_slot = (uint32_t *) &opline->op1;
	} else if (opcode == ZEND_JMPZ || opcode == ZEND_JMPNZ ||
	           opcode == ZEND_JMPZNZ || opcode == ZEND_JMPZ_EX ||
	           opcode == ZEND_JMPNZ_EX || opcode == 0x98) {
		operand_slot = (uint32_t *) &opline->op2;
	} else {
		return 0;
	}

	base = (uint32_t) (uintptr_t) op_array->opcodes;
	target = *operand_slot;
	adjusted_current = (uint32_t) (uintptr_t) opline;
	current_index = (uint32_t) (opline - op_array->opcodes);
	last_index = (uint32_t) op_array->last - 1u;
	map_a = desc[25];
	map_b = desc[26];

	if (map_a != 0) {
		if (!ic_read_u32_array(map_a, current_index, &current_delta)) {
			return 0;
		}
		adjusted_current -= 28u * current_delta;
	}

	if (target >= adjusted_current) {
		range_start = adjusted_current + 28u;
		range_end = base + 28u * last_index;
		if (map_a != 0) {
			if (!ic_read_u32_array(map_a, last_index, &end_delta)) {
				return 0;
			}
			range_end -= 28u * end_delta;
		}
	} else {
		range_start = base;
		range_end = adjusted_current - 28u;
	}

	if (range_end < range_start) {
		return 0;
	}

	c0 = desc[7];
	c4 = desc[8];
	c8 = desc[9];
	c12 = desc[10];
	if (!ic_read_u32_ptr(desc[11], &c16) ||
	    !ic_read_u32_ptr(desc[12], &c20) ||
	    !ic_read_u32_ptr(desc[13], &c24) ||
	    !ic_read_u32_ptr(desc[14], &c28)) {
		return 0;
	}

	sum = c0 + c4 + c8 + c12 + c16 + c20 + c24;
	den = sum + c24 + 17u;
	if (den == 0) {
		return 0;
	}
	rnd = c0 + (c28 % den) + c4 + c8 + c12 + c16 + c20 + c24;

	span_ops = (int32_t) ((range_end - range_start) / 28u);
	if (span_ops < 0) {
		return 0;
	}
	step = (int32_t) (rnd % (uint32_t) (span_ops + 1));
	if (step == 0) {
		step = 1;
	}

	candidate = target - (uint32_t) (28 * step);
	if (candidate < range_start) {
		underflow_steps = 1 - (int32_t) ((range_start - target) / 28u) - step;
		candidate = range_end + (uint32_t) (28 * underflow_steps);
	}

	if (map_a != 0) {
		uint32_t candidate_index;
		if (candidate < base) {
			return 0;
		}
		candidate_index = (candidate - base) / 28u;
		if (candidate_index != 0) {
			if (!ic_read_u32_array(map_b, candidate_index - 1u, &candidate_delta)) {
				return 0;
			}
		}
		candidate += 28u * candidate_delta;
	}

	if (dasm_index_from_address_base((uintptr_t) candidate, (uintptr_t) op_array->opcodes, op_array->last) < 0) {
		return 0;
	}

	*operand_slot = candidate;
	opline->lineno |= 0x200000u;
	return candidate != target;
}

#ifdef PHP_WIN32
__declspec(naked) static uint32_t __cdecl opcodedump_call_ic_remap(void *fn, void *ctx, zend_op_array *op_array, zend_op *opline, uint32_t opcode, uint32_t map_a, uint32_t map_b)
{
	__asm {
		mov  eax, [esp+4]
		mov  ecx, [esp+8]
		mov  edx, [esp+0Ch]
		push dword ptr [esp+1Ch]
		push dword ptr [esp+1Ch]
		push dword ptr [esp+1Ch]
		push dword ptr [esp+1Ch]
		call eax
		add  esp, 10h
		ret
	}
}

static int ic_call_loader_remap_one(zend_op_array *op_array, zend_op *opline, zend_uchar opcode, const uint32_t *desc, uintptr_t loader_base)
{
	void *fn;
	void *ctx;
	uint32_t before_raw;
	uint32_t after_raw;

	if (op_array == NULL || opline == NULL || desc == NULL || loader_base == 0) {
		return 0;
	}
	if ((opline->lineno & 0x200000u) != 0) {
		return 0;
	}

	before_raw = opcodedump_remap_operand_raw(opline, opcode);
	fn = (void *)(loader_base + IC_REMAP_JUMPS_RVA);
	ctx = (void *)(desc + 7);

	opcodedump_call_ic_remap(fn, ctx, op_array, opline, (uint32_t)opcode, desc[25], desc[26]);

	after_raw = opcodedump_remap_operand_raw(opline, opcode);
	return ((opline->lineno & 0x200000u) != 0) && after_raw != before_raw;
}
#endif

static int ic_remap_jump_targets(zend_op_array *op_array, uintptr_t loader_base, int *attempted_out)
{
	const uint32_t *desc;
	const uint32_t *runtime_desc;
	void *ctx;
	zend_long i;
	int remapped = 0;
	int attempted = 0;
	char focus[128];
	DWORD focus_len;

	if (attempted_out != NULL) {
		*attempted_out = 0;
	}
	if (!ic_jump_remap_enabled() || loader_base == 0 || op_array == NULL ||
	    op_array->opcodes == NULL || op_array->last <= 0 || op_array->last >= 65536) {
		return 0;
	}

	desc = (const uint32_t *) ic_lookup_desc(op_array);
	if (!dasm_ic_committed_readable_ptr(desc)) {
		return 0;
	}

	focus_len = GetEnvironmentVariableA("OPCODEDUMP_IC_REMAP_FUNCTION", focus, sizeof(focus));
	if (focus_len > 0 && focus_len < sizeof(focus)) {
		const char *fn_name = op_array->function_name ? ZSTR_VAL(op_array->function_name) : "{main}";
		if (strcmp(focus, fn_name) != 0) {
			return 0;
		}
	}

	/* Match the guard used by the lazy jump handlers before they call
	 * sub_1000ADC0. desc[21] is the loader runtime descriptor used for
	 * version/feature checks; desc + 0x1c is the PRNG/context block. */
	runtime_desc = (const uint32_t *) (uintptr_t) desc[21];
	if (!dasm_ic_committed_readable_ptr(runtime_desc) ||
	    !dasm_ic_committed_readable_ptr((const uint8_t *)runtime_desc + 132) ||
	    runtime_desc[33] <= 8 ||
	    runtime_desc[31] < 53) {
		return 0;
	}

	/* Loader handlers call sub_1000ADC0 with ECX = desc + 0x1c and stack args
	 * desc[25]/desc[26]. Validate the pointer slots that the remapper derefs. */
	ctx = (void *) (desc + 7);
	if (!dasm_ic_committed_readable_ptr(ctx) ||
	    !dasm_ic_committed_readable_ptr((const void *) (uintptr_t) desc[13]) ||
	    !dasm_ic_committed_readable_ptr((const void *) (uintptr_t) desc[12]) ||
	    !dasm_ic_committed_readable_ptr((const void *) (uintptr_t) desc[11]) ||
	    !dasm_ic_committed_readable_ptr((const void *) (uintptr_t) desc[14])) {
		return 0;
	}

	for (i = 0; i < (zend_long) op_array->last; ++i) {
		zend_op *opline = &op_array->opcodes[i];
		zend_uchar decoded_opcode = dasm_ic_display_opcode(op_array, opline, opline->opcode);

		if (!ic_opcode_is_remappable_jump(decoded_opcode)) {
			continue;
		}

		attempted++;
		if ((opline->lineno & 0x200000u) != 0) {
			remapped++;
			continue;
		}
#ifdef PHP_WIN32
		if (GetEnvironmentVariableA("OPCODEDUMP_IC_STATIC_REMAP", NULL, 0) > 0) {
			ic_remap_one_jump_operand(op_array, opline, decoded_opcode, desc);
		} else {
			ic_call_loader_remap_one(op_array, opline, decoded_opcode, desc, loader_base);
		}
#else
		ic_remap_one_jump_operand(op_array, opline, decoded_opcode, desc);
#endif
		if ((opline->lineno & 0x200000u) != 0) {
			remapped++;
		}
	}

	if (attempted_out != NULL) {
		*attempted_out = attempted;
	}
	return remapped;
}
#else
static zend_uchar dasm_ic_display_opcode(const zend_op_array *op_array, const zend_op *opline, zend_uchar opcode)
{
	return opcode;
}
#endif

static char *dasm_hex_encode(const unsigned char *data, size_t len)
{
	static const char hex[] = "0123456789abcdef";
	char *out;
	size_t i;

	if (data == NULL || len > 1048576) {
		return NULL;
	}

	out = (char *)emalloc((len * 2) + 1);
	for (i = 0; i < len; ++i) {
		out[i * 2]     = hex[(data[i] >> 4) & 0x0f];
		out[i * 2 + 1] = hex[data[i] & 0x0f];
	}
	out[len * 2] = '\0';
	return out;
}

static void dasm_add_zend_string_and_hex(zval *dst, const char *field,
                                         const char *hex_field, zend_string *str)
{
	const char *value = NULL;
	size_t value_len = 0;
	char *hex = NULL;

	if (str == NULL) {
		add_assoc_null(dst, field);
		add_assoc_null(dst, hex_field);
		return;
	}

#ifdef PHP_WIN32
	__try {
		if (dasm_ic_committed_readable_ptr(str)) {
			value = ZSTR_VAL(str);
			value_len = ZSTR_LEN(str);
			if (value_len > 1048576 ||
			    !dasm_ic_committed_readable_ptr(value) ||
			    !dasm_ic_committed_readable_ptr(value + value_len)) {
				value = NULL;
				value_len = 0;
			}
		}
	} __except(EXCEPTION_EXECUTE_HANDLER) {
		value = NULL;
		value_len = 0;
	}
#else
	value = ZSTR_VAL(str);
	value_len = ZSTR_LEN(str);
#endif

	if (value == NULL) {
		add_assoc_null(dst, field);
		add_assoc_null(dst, hex_field);
		return;
	}

	add_assoc_stringl(dst, field, (char *)value, value_len);
	hex = dasm_hex_encode((const unsigned char *)value, value_len);
	if (hex) {
		add_assoc_string(dst, hex_field, hex);
		efree(hex);
	} else {
		add_assoc_null(dst, hex_field);
	}
}

static void dasm_add_parent_op_array_info(zval *dst, const zend_op_array *parent)
{
	if (parent == NULL) {
		add_assoc_null(dst, "parent_function_name");
		add_assoc_null(dst, "parent_function_name_hex");
		add_assoc_null(dst, "parent_filename");
		add_assoc_null(dst, "parent_filename_hex");
		add_assoc_null(dst, "parent_scope");
		add_assoc_null(dst, "parent_scope_hex");
		return;
	}

	dasm_add_zend_string_and_hex(dst, "parent_function_name",
	                             "parent_function_name_hex", parent->function_name);
	dasm_add_zend_string_and_hex(dst, "parent_filename",
	                             "parent_filename_hex", parent->filename);
	if (parent->scope) {
		dasm_add_zend_string_and_hex(dst, "parent_scope",
		                             "parent_scope_hex", parent->scope->name);
	} else {
		add_assoc_null(dst, "parent_scope");
		add_assoc_null(dst, "parent_scope_hex");
	}
}

static void inline dasm_zend_op(zval *dst, const zend_op_array *op_array, const zend_op  *src )
{
	const zend_op *raw_src;
	zend_op decoded_src;
	const char *op1_type_name;
	const char *op2_type_name;
	const char *result_type_name;
	zend_long op1_constant;
	zend_long op2_constant;
	zend_long result_constant;
	zend_long op1_value;
	zend_long op2_value;
	zend_long result_value;
	zend_uchar display_opcode;

	raw_src = src;
	display_opcode = dasm_ic_display_opcode(op_array, src, src->opcode);
	decoded_src = *src;
	decoded_src.opcode = display_opcode;
	src = &decoded_src;

	op1_type_name = dasm_znode_type_name(src->op1_type);
	op2_type_name = dasm_znode_type_name(src->op2_type);
	result_type_name = dasm_znode_type_name(src->result_type);

	op1_constant = src->op1.constant;
	op2_constant = src->op2.constant;
	result_constant = src->result.constant;

	if (src->op1_type == IS_CONST) {
		zend_long literal_index = dasm_literal_index(op_array, src->op1.zv);
		if (literal_index >= 0) {
			op1_constant = literal_index;
		}
	}

	if (src->op2_type == IS_CONST) {
		zend_long literal_index = dasm_literal_index(op_array, src->op2.zv);
		if (literal_index >= 0) {
			op2_constant = literal_index;
		}
	}

	if (src->result_type == IS_CONST) {
		zend_long literal_index = dasm_literal_index(op_array, src->result.zv);
		if (literal_index >= 0) {
			result_constant = literal_index;
		}
	}

	add_assoc_long_ex(dst, ("opcode"), (sizeof("opcode")), display_opcode);
	add_assoc_long_ex(dst, ("op1_type"), (sizeof("op1_type")), src->op1_type);
	add_assoc_long_ex(dst, ("op2_type"), (sizeof("op2_type")), src->op2_type);
	add_assoc_long_ex(dst, ("result_type"), (sizeof("result_type")), src->result_type);
	add_assoc_long_ex(dst, ("extended_value"), (sizeof("extended_value")), src->extended_value);
	/* Mask ionCube-injected bits from lineno (bits 0x600000 set by ionCube encoder) */
	add_assoc_long_ex(dst, ("lineno"), (sizeof("lineno")), src->lineno & ~0x600000u);
	if (zend_get_opcode_name(display_opcode) != NULL) {
		add_assoc_string(dst, "opcode_name", (char *) zend_get_opcode_name(display_opcode));
	}

	if (op1_type_name != NULL) {
		add_assoc_string(dst, "op1_type_name", (char *) op1_type_name);
	}
	if (op2_type_name != NULL) {
		add_assoc_string(dst, "op2_type_name", (char *) op2_type_name);
	}
	if (result_type_name != NULL) {
		add_assoc_string(dst, "result_type_name", (char *) result_type_name);
	}

	dasm_add_literal(dst, "op1.literal", op_array, src->op1_type, src->op1);
	dasm_add_literal(dst, "op2.literal", op_array, src->op2_type, src->op2);
	dasm_add_literal(dst, "result.literal", op_array, src->result_type, src->result);

	dasm_add_cv_name(dst, "op1.cv_name", op_array, src->op1_type, src->op1);
	dasm_add_cv_name(dst, "op2.cv_name", op_array, src->op2_type, src->op2);
	dasm_add_cv_name(dst, "result.cv_name", op_array, src->result_type, src->result);

	result_value = dasm_operand_value(op_array, raw_src, src->opcode, 3, src->result_type, src->result, result_constant);
	op1_value = dasm_operand_value(op_array, raw_src, src->opcode, 1, src->op1_type, src->op1, op1_constant);
	op2_value = dasm_operand_value(op_array, raw_src, src->opcode, 2, src->op2_type, src->op2, op2_constant);


	add_assoc_long_ex(dst, ("result.constant"), (sizeof("result.constant")), result_value);
	add_assoc_long_ex(dst, ("result.var"), (sizeof("result.var")), result_value);
	add_assoc_long_ex(dst, ("result.num"), (sizeof("result.num")), result_value);
	add_assoc_long_ex(dst, ("result.opline_num"), (sizeof("result.opline_num")), result_value);

	add_assoc_long_ex(dst, ("op1.constant"), (sizeof("op1.constant")), op1_value);
	add_assoc_long_ex(dst, ("op1.var"), (sizeof("op1.var")), op1_value);
	add_assoc_long_ex(dst, ("op1.num"), (sizeof("op1.num")), op1_value);
	add_assoc_long_ex(dst, ("op1.opline_num"), (sizeof("op1.opline_num")), op1_value);

	add_assoc_long_ex(dst, ("op2.constant"), (sizeof("op2.constant")), op2_value);
	add_assoc_long_ex(dst, ("op2.var"), (sizeof("op2.var")), op2_value);
	add_assoc_long_ex(dst, ("op2.num"), (sizeof("op2.num")), op2_value);
	add_assoc_long_ex(dst, ("op2.opline_num"), (sizeof("op2.opline_num")), op2_value);
	add_assoc_long(dst, "handler", (zend_long) (uintptr_t) src->handler);

	dasm_add_jump_target_meta(dst, "op1", op_array, raw_src, src->opcode, 1, src->op1);
	dasm_add_jump_target_meta(dst, "op2", op_array, raw_src, src->opcode, 2, src->op2);
	dasm_add_jump_target_meta(dst, "result", op_array, raw_src, src->opcode, 3, src->result);

	/* ZEND_JMPZNZ: extended_value holds the second jump target (non-zero/non-null branch).
	 * On 32-bit (ZEND_USE_ABS_JMP_ADDR=1): stored as absolute opline pointer cast to uint32_t.
	 * On 64-bit (ZEND_USE_ABS_JMP_ADDR=0): stored as relative byte offset from current opline. */
	if (display_opcode == ZEND_JMPZNZ) {
		zend_long ev_index = -1;
#if ZEND_USE_ABS_JMP_ADDR
		ev_index = dasm_index_from_address_base(
			(uintptr_t)(uint32_t)raw_src->extended_value,
			(uintptr_t)op_array->opcodes, op_array->last);
#else
		{
			const zend_op *ev_target = (const zend_op *)((const char *)raw_src + (int32_t)raw_src->extended_value);
			if (op_array->opcodes && ev_target >= op_array->opcodes &&
			    ev_target < (op_array->opcodes + op_array->last)) {
				ev_index = (zend_long)(ev_target - op_array->opcodes);
			}
		}
#endif
		add_assoc_long(dst, "jmpznz_true_opline", ev_index);
	}

}


#if defined(ZEND_ENGINE_7_0)
static void inline dasm_zend_brk_cont_element(zval *dst, const zend_brk_cont_element * src)
{
	add_assoc_long_ex(dst, ("start"), (sizeof("start")), src->start);
	add_assoc_long_ex(dst, ("cont"), (sizeof("cont")), src->cont);
	add_assoc_long_ex(dst, ("brk"), (sizeof("brk")), src->brk);
	add_assoc_long_ex(dst, ("parent"), (sizeof("parent")), src->parent);
}
#endif

#if defined(ZEND_ENGINE_7_1)
static void inline dasm_zend_live_range(zval *dst, const zend_live_range *src )
{
	add_assoc_long_ex(dst, ("var"), (sizeof("var")), src->var);
	add_assoc_long_ex(dst, ("start"), (sizeof("start")), src->start);
	add_assoc_long_ex(dst, ("end"), (sizeof("end")), src->end);
}
#endif


static void inline dasm_zend_try_catch_element(zval *dst, const zend_try_catch_element *src)
{
	add_assoc_long_ex(dst, ("try_op"), (sizeof("try_op")), src->try_op);
	add_assoc_long_ex(dst, ("catch_op"), (sizeof("catch_op")), src->catch_op);
	add_assoc_long_ex(dst, ("finally_op"), (sizeof("finally_op")), src->finally_op);
	add_assoc_long_ex(dst, ("finally_end"), (sizeof("finally_end")), src->finally_end);
}




static void inline dasm_HashTable(zval *dst, HashTable *src)
{
	zend_ulong num_key;
	zend_string *key;
	zval *val;

	ZEND_HASH_FOREACH_KEY_VAL(src, num_key, key, val) {
		zval zv;
		ZVAL_COPY(&zv, val);   /* take a real reference: the op_array keeps owning its copy */
		if (key) {
			add_assoc_zval_ex(dst, ZSTR_VAL(key), ZSTR_LEN(key) + 1, &zv);
		} else {
			add_index_zval(dst, num_key, &zv);
		}
	} ZEND_HASH_FOREACH_END();
}
/* }}} */


static void inline dasm_function_table(zval *dst, const HashTable *src)
{
	zend_function *zif;

	ZEND_HASH_FOREACH_PTR(src, zif) {
		if (zif->common.type == ZEND_USER_FUNCTION) {
			zval zv;
			zend_op_array *op_array;
			array_init(&zv);
			add_assoc_long(&zv, "type", zif->type);
			op_array = &(zif->op_array);
			dasm_zend_op_array(&zv, op_array);

			zval array;
			array_init(&array);
			add_assoc_zval(&array, "op_array", &zv);
			add_assoc_zval_ex(dst, ZSTR_VAL(zif->common.function_name), ZSTR_LEN(zif->common.function_name) + 1, &array);
		}

	} ZEND_HASH_FOREACH_END();

}
/* }}} */

static void inline dasm_merge_extra_function_table(zval *dst)
{
	zend_string *key;
	zval *value;

	if (Z_TYPE(opcodedump_extra_function_table) != IS_ARRAY) {
		return;
	}

	ZEND_HASH_FOREACH_STR_KEY_VAL(Z_ARRVAL(opcodedump_extra_function_table), key, value) {
		zval copy;
		if (!key) {
			continue;
		}
		ZVAL_DUP(&copy, value);
		add_assoc_zval_ex(dst, ZSTR_VAL(key), ZSTR_LEN(key) + 1, &copy);
	} ZEND_HASH_FOREACH_END();
}
/* }}} */


static void inline _dasm_properties_info(zval *dst, const zend_property_info  *src )
{
	if (src->name == NULL) {
		add_assoc_null(dst, "name");
		add_assoc_long(dst, "name_len", 0);
	} else {
		add_assoc_string(dst, "name", ZSTR_VAL(src->name));
		add_assoc_long(dst, "name_len", ZSTR_LEN(src->name));
	}


	if (src->doc_comment == NULL) {
		add_assoc_null(dst, "doc_comment");
		add_assoc_long(dst, "doc_comment_len", 0);
	} else {
		add_assoc_string(dst, "doc_comment", ZSTR_VAL(src->doc_comment));
		add_assoc_long(dst, "doc_comment_len", ZSTR_LEN(src->doc_comment));
	}

	add_assoc_long(dst, "offset", src->offset);
	add_assoc_long(dst, "flags", src->flags);

	if (src->ce->name == NULL) {
		add_assoc_null(dst, "ce");
	} else {
		add_assoc_string(dst, "ce", ZSTR_VAL(src->ce->name));
	}
}


/* {{{ add_class_vars */
static void inline dasm_properties_info(zval *dst, zend_class_entry *ce, int statics)
{
	zend_property_info *prop_info;
	zval *prop;
	zend_string *key;

	ZEND_HASH_FOREACH_STR_KEY_PTR(&ce->properties_info, key, prop_info) {
		if (((prop_info->flags & ZEND_ACC_SHADOW) &&
		     prop_info->ce != ce) ||
		    ((prop_info->flags & ZEND_ACC_PROTECTED) &&
		     !zend_check_protected(prop_info->ce, ce)) ||
		    ((prop_info->flags & ZEND_ACC_PRIVATE) &&
		     prop_info->ce != ce)) {
			continue;
		}
		prop = NULL;
		if (statics && (prop_info->flags & ZEND_ACC_STATIC) != 0) {
			prop = &ce->default_static_members_table[prop_info->offset];
		} else if (!statics && (prop_info->flags & ZEND_ACC_STATIC) == 0) {
			prop = &ce->default_properties_table[OBJ_PROP_TO_NUM(prop_info->offset)];
		}
		if (!prop) {
			continue;
		}


		zval zv;
		array_init(&zv);

		_dasm_properties_info(&zv, prop_info);
		/* Export the resolved default value (prop was computed but previously unused — bug fix). */
#ifdef PHP_WIN32
		__try {
			if (dasm_ic_committed_readable_ptr(prop) && Z_TYPE_P(prop) != IS_UNDEF) {
				zval prop_copy;
				ZVAL_COPY_VALUE(&prop_copy, prop);
				add_assoc_zval(&zv, "default_value", &prop_copy);
				add_assoc_bool(&zv, "has_default_value", 1);
			} else {
				add_assoc_null(&zv, "default_value");
				add_assoc_bool(&zv, "has_default_value", 0);
			}
		} __except(EXCEPTION_EXECUTE_HANDLER) {
			add_assoc_null(&zv, "default_value");
			add_assoc_bool(&zv, "has_default_value", 0);
		}
#else
		if (Z_TYPE_P(prop) != IS_UNDEF) {
			zval prop_copy;
			ZVAL_COPY_VALUE(&prop_copy, prop);
			add_assoc_zval(&zv, "default_value", &prop_copy);
			add_assoc_bool(&zv, "has_default_value", 1);
		} else {
			add_assoc_null(&zv, "default_value");
			add_assoc_bool(&zv, "has_default_value", 0);
		}
#endif
		add_assoc_zval_ex(dst, ZSTR_VAL(prop_info->name), ZSTR_LEN(prop_info->name) + 1, &zv);
	} ZEND_HASH_FOREACH_END();

}
/* }}} */


static void inline dasm_zend_class_entry(zval *dst,  zend_class_entry *src)
{

	add_assoc_long_ex(dst, ("type"), (sizeof("type")), src->type);
	if (src->name == NULL) {
		add_assoc_null(dst, "name");
		add_assoc_long(dst, "name_len", 0);
	} else {
		add_assoc_string(dst, "name", ZSTR_VAL(src->name));
		add_assoc_long(dst, "name_len", ZSTR_LEN(src->name));
	}


	if (src->parent) {
		add_assoc_string(dst, "parent", ZSTR_VAL(src->parent->name));
	} else {
		add_assoc_null_ex(dst, ("parent"), (sizeof("parent")));
		assert(src->parent == NULL);
	}

	add_assoc_long_ex(dst, ("refcount"), (sizeof("refcount")), src->refcount);
	add_assoc_long_ex(dst, ("ce_flags"), (sizeof("ce_flags")), src->ce_flags);
	add_assoc_long_ex(dst, ("default_properties_count"), (sizeof("default_properties_count")), src->default_properties_count);

	add_assoc_long_ex(dst, ("default_static_members_count"), (sizeof("default_static_members_count")), src->default_static_members_count);

	if (src->default_properties_table) {
		zval table;
		array_init(&table);
		for (int i= 0; i < src->default_properties_count; i++) {
			zval zv;
			ZVAL_COPY_VALUE(&zv, src->default_properties_table + i);
			add_next_index_zval(&table, &zv);
		}
		add_assoc_zval(dst, "default_properties_table", &table);
	}else{
		add_assoc_null_ex(dst, ("default_properties_table"), (sizeof("default_properties_table")));
	}

	if (src->default_static_members_table) {
		zval table;
		array_init(&table);
		for (int i= 0; i < src->default_static_members_count; i++) {
			zval zv;
			ZVAL_COPY_VALUE(&zv, src->default_static_members_table + i);
			add_next_index_zval(&table, &zv);
		}
		add_assoc_zval(dst, "default_static_members_table", &table);
	}else{
		add_assoc_null_ex(dst, ("default_static_members_table"), (sizeof("default_static_members_table")));
	}

	do {
		zval zv;
		array_init(&zv);
		dasm_function_table(&zv, &src->function_table);
		add_assoc_zval(dst, "function_table", &zv);
	} while(0);

	do {
		zval zv;
		array_init(&zv);
		dasm_properties_info(&zv, src, 0);
		dasm_properties_info(&zv, src, 1);
		add_assoc_zval(dst, "properties_info", &zv);
	} while(0);

	/* Class constants table.
	 * PHP 7.1+: constants_table stores zend_class_constant* (via IS_PTR).
	 * PHP 7.0:  constants_table stores zval directly. */
	do {
		zval ctable;
		array_init(&ctable);
#ifdef PHP_WIN32
		__try {
#endif
#if defined(ZEND_ENGINE_7_1)
		{
			zend_string *key;
			zend_class_constant *c;
			ZEND_HASH_FOREACH_STR_KEY_PTR(&src->constants_table, key, c) {
				if (!key || !c) continue;
				zval entry;
				array_init(&entry);
				if (Z_TYPE(c->value) != IS_UNDEF) {
					zval val_copy;
					ZVAL_COPY_VALUE(&val_copy, &c->value);
					add_assoc_zval(&entry, "value", &val_copy);
				} else {
					add_assoc_null(&entry, "value");
				}
				if (c->doc_comment) {
					add_assoc_string(&entry, "doc_comment", ZSTR_VAL(c->doc_comment));
				} else {
					add_assoc_null(&entry, "doc_comment");
				}
				if (c->ce && c->ce->name) {
					add_assoc_string(&entry, "ce", ZSTR_VAL(c->ce->name));
				} else {
					add_assoc_null(&entry, "ce");
				}
				add_assoc_zval_ex(&ctable, ZSTR_VAL(key), ZSTR_LEN(key) + 1, &entry);
			} ZEND_HASH_FOREACH_END();
		}
#elif defined(ZEND_ENGINE_7_0)
		{
			zend_string *key;
			zval *val;
			ZEND_HASH_FOREACH_STR_KEY_VAL(&src->constants_table, key, val) {
				if (!key || !val) continue;
				zval val_copy;
				ZVAL_COPY_VALUE(&val_copy, val);
				add_assoc_zval_ex(&ctable, ZSTR_VAL(key), ZSTR_LEN(key) + 1, &val_copy);
			} ZEND_HASH_FOREACH_END();
		}
#endif
#ifdef PHP_WIN32
		} __except(EXCEPTION_EXECUTE_HANDLER) {}
#endif
		add_assoc_zval(dst, "constants_table", &ctable);
	} while(0);

	/* Interfaces implemented by this class. */
	do {
		zval ifaces;
		array_init(&ifaces);
#ifdef PHP_WIN32
		__try {
#endif
		if (src->interfaces && src->num_interfaces > 0 && src->num_interfaces < 256) {
			uint32_t i;
			for (i = 0; i < src->num_interfaces; i++) {
				zend_class_entry *iface = src->interfaces[i];
				if (iface && iface->name) {
					add_next_index_string(&ifaces, ZSTR_VAL(iface->name));
				}
			}
		}
#ifdef PHP_WIN32
		} __except(EXCEPTION_EXECUTE_HANDLER) {}
#endif
		add_assoc_zval(dst, "interfaces", &ifaces);
	} while(0);

	/* Traits used by this class.
	 * CAUTION: ionCube stores its decode descriptor in ce->traits (byte offset 124)
	 * before IC_STEP1 is called. After ic_force_decode_all() / step1, this field
	 * contains real trait pointers or NULL. Wrapped in __try for safety. */
	do {
		zval tlist;
		array_init(&tlist);
#ifdef PHP_WIN32
		__try {
#endif
		if (src->traits && src->num_traits > 0 && src->num_traits < 64
#ifdef PHP_WIN32
		    && dasm_ic_committed_readable_ptr(src->traits)
		    && dasm_ic_committed_readable_ptr((const char *)src->traits + (src->num_traits - 1) * sizeof(void *))
#endif
		) {
			uint32_t i;
			for (i = 0; i < src->num_traits; i++) {
				zend_class_entry *trait = src->traits[i];
#ifdef PHP_WIN32
				if (trait && dasm_ic_committed_readable_ptr(trait) && trait->name &&
				    dasm_ic_committed_readable_ptr(trait->name)) {
#else
				if (trait && trait->name) {
#endif
					add_next_index_string(&tlist, ZSTR_VAL(trait->name));
				}
			}
		}
#ifdef PHP_WIN32
		} __except(EXCEPTION_EXECUTE_HANDLER) {}
#endif
		add_assoc_zval(dst, "traits", &tlist);
	} while(0);

}
/* }}} */

static void inline dasm_class_table(zval *dst, const HashTable *src)
{

	zend_class_entry *ce;

	ZEND_HASH_FOREACH_PTR(src, ce) {
		if (ce->type == ZEND_USER_CLASS) {
		    zval zv;
			array_init(&zv);
			dasm_zend_class_entry(&zv, ce);
			add_assoc_zval_ex(dst, ZSTR_VAL(ce->name), ZSTR_LEN(ce->name) + 1, &zv);
		}
	} ZEND_HASH_FOREACH_END();
}
/* }}} */

static void inline dasm_merge_extra_class_table(zval *dst)
{
	zend_string *key;
	zval *value;

	if (Z_TYPE(opcodedump_extra_class_table) != IS_ARRAY) {
		return;
	}

	ZEND_HASH_FOREACH_STR_KEY_VAL(Z_ARRVAL(opcodedump_extra_class_table), key, value) {
		zval copy;
		if (!key) {
			continue;
		}
		ZVAL_DUP(&copy, value);
		add_assoc_zval_ex(dst, ZSTR_VAL(key), ZSTR_LEN(key) + 1, &copy);
	} ZEND_HASH_FOREACH_END();
}
/* }}} */


static void inline dasm_lambda_closures(zval *dst, const zend_op_array *parent)
{
	zval closures, report;
	uint32_t declared = 0;
	uint32_t dumped = 0;
	HashTable *function_table = CG(function_table) ? CG(function_table) : EG(function_table);
	int i;

	array_init(&closures);

	if (parent && parent->opcodes && parent->last > 0 && parent->last < 65536 &&
	    parent->literals && parent->last_literal > 0 && parent->last_literal < 65536) {
		for (i = 0; i < (int)parent->last; ++i) {
			const zend_op *opline = &(parent->opcodes[i]);
			zend_uchar opcode = dasm_ic_display_opcode(parent, opline, opline->opcode);
			zend_long literal_index = -1;
			zend_string *lambda_id = NULL;
			zval *zfunc = NULL;
			zend_function *func = NULL;
			zval entry;

			if (opcode != ZEND_DECLARE_LAMBDA_FUNCTION) {
				continue;
			}

			declared++;
			array_init(&entry);
			add_assoc_long(&entry, "opcode_index", (zend_long)i);
			add_assoc_long(&entry, "opcode", (zend_long)opcode);

			if (opline->op1_type == IS_CONST) {
				literal_index = dasm_literal_index(parent, opline->op1.zv);
			}
			add_assoc_long(&entry, "literal_index", literal_index);

			if (literal_index >= 0 && literal_index < (zend_long)parent->last_literal &&
			    Z_TYPE(parent->literals[literal_index]) == IS_STRING) {
				lambda_id = Z_STR(parent->literals[literal_index]);
				dasm_add_zend_string_and_hex(&entry, "lambda_id", "lambda_id_hex", lambda_id);
			} else {
				add_assoc_null(&entry, "lambda_id");
				add_assoc_null(&entry, "lambda_id_hex");
			}

			dasm_add_parent_op_array_info(&entry, parent);

			if (function_table && lambda_id) {
#ifdef PHP_WIN32
				__try {
					zfunc = zend_hash_find(function_table, lambda_id);
				} __except(EXCEPTION_EXECUTE_HANDLER) {
					zfunc = NULL;
				}
#else
				zfunc = zend_hash_find(function_table, lambda_id);
#endif
			}

			if (zfunc && Z_TYPE_P(zfunc) == IS_PTR) {
				func = (zend_function *)Z_PTR_P(zfunc);
			} else if (zfunc && Z_TYPE_P(zfunc) == IS_INDIRECT) {
				zval *indirect = Z_INDIRECT_P(zfunc);
				if (indirect && Z_TYPE_P(indirect) == IS_PTR) {
					func = (zend_function *)Z_PTR_P(indirect);
				}
			}

			if (func && func->type == ZEND_USER_FUNCTION) {
				zval op_array_dump;
				array_init(&op_array_dump);
#ifdef PHP_WIN32
				__try {
					dasm_zend_op_array(&op_array_dump, &(func->op_array));
					add_assoc_zval(&entry, "op_array", &op_array_dump);
					dumped++;
				} __except(EXCEPTION_EXECUTE_HANDLER) {
					zval_ptr_dtor(&op_array_dump);
					add_assoc_null(&entry, "op_array");
				}
#else
				dasm_zend_op_array(&op_array_dump, &(func->op_array));
				add_assoc_zval(&entry, "op_array", &op_array_dump);
				dumped++;
#endif
			} else {
				add_assoc_null(&entry, "op_array");
			}

			add_next_index_zval(&closures, &entry);
		}
	}

	array_init(&report);
	add_assoc_long(&report, "declared_lambdas", declared);
	add_assoc_long(&report, "dumped_closure_op_arrays", dumped);
	add_assoc_long(&report, "missing", declared >= dumped ? declared - dumped : 0);

	add_assoc_zval(dst, "closures", &closures);
	add_assoc_zval(dst, "closure_report", &report);
}

void dasm_zend_op_array(zval *dst, const zend_op_array *src )
{
	/* ionCube protection: sentinel op_arrays have opcodes field = small odd integer (1,3,5,7).
	 * reserved[3] → 80-byte ionCube descriptor → [offset 76] fn_ptr → [offset 40] real zend_op_array. */
	zend_op_array _ic_fixup;

	if (src == NULL) {
		return;  /* failed compile: nothing to serialise */
	}

	if (src->opcodes && ((uintptr_t)(src->opcodes) & 3)) {
		const zend_op_array *_real = NULL;
		void *_ic_desc = NULL;
#ifdef PHP_WIN32
		__try {
			if (src->reserved[3]) {
				const uint32_t *_desc = (const uint32_t *)src->reserved[3];
				_ic_desc = src->reserved[3];
				uint32_t _fn_ptr_val = _desc[19]; /* descriptor offset 76 */
				if (_fn_ptr_val) {
					const uint32_t *_fn_ptr = (const uint32_t *)_fn_ptr_val;
					uint32_t _real_oa_addr = _fn_ptr[10]; /* fn_ptr offset 40 */
					if (_real_oa_addr) {
						const zend_op_array *_cand = (const zend_op_array *)_real_oa_addr;
						if (_cand->type == ZEND_USER_FUNCTION &&
							_cand->last > 0 && _cand->last < 65536 &&
							_cand->opcodes != NULL) {
							_real = _cand;
							ic_remember_desc(_cand, _ic_desc);
						}
					}
				}
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			_real = NULL;
		}
#endif
		if (_real) {
			_ic_fixup = *_real;
			_ic_fixup.reserved[3] = _ic_desc;
			src = &_ic_fixup;
		} else {
			memset(&_ic_fixup, 0, sizeof(_ic_fixup));
			_ic_fixup.type          = src->type;
			_ic_fixup.function_name = src->function_name;
			_ic_fixup.fn_flags      = src->fn_flags & ~ZEND_ACC_DONE_PASS_TWO;
			_ic_fixup.filename      = src->filename;
			src = &_ic_fixup;
		}
	}

#ifdef PHP_WIN32
	/* Recover ionCube's run-time-biased integer constants on the exact op_array
	 * that is about to be serialised (after any sentinel fixup resolved `src`). */
	ic_decode_lazy_int_constants((zend_op_array *) src);
#endif

	assert(sizeof(zend_uchar) == sizeof(src->type));
	add_assoc_long_ex(dst, ("type"), (sizeof("type")), src->type);

	if (src->function_name == NULL) {
		add_assoc_null(dst,  "function_name");
	} else {
		add_assoc_string(dst, "function_name", ZSTR_VAL(src->function_name));
	}

	add_assoc_long_ex(dst, ("fn_flags"), (sizeof("fn_flags")), dasm_normalize_fn_flags(src->fn_flags));

	if (src->arg_info && src->num_args > 0 && src->num_args < 256) {
		int i;

		zval arr;
		array_init(&arr);

		for (i = 0; i < (int)src->num_args; ++i) {
			zval zv;
			array_init(&zv);
			dasm_zend_arg_info (&zv, &(src->arg_info[i]));
			add_next_index_zval(&arr, &zv);
		}
		add_assoc_zval(dst, "arg_info", &arr);
	}else{
		add_assoc_null(dst, ("arg_info"));
	}

	add_assoc_long_ex(dst, ("num_args"), (sizeof("num_args")), src->num_args);
	add_assoc_long_ex(dst, ("required_num_args"), (sizeof("required_num_args")), src->required_num_args);

	/* Return type hint: PHP 7.1 stores it at arg_info[-1] when ZEND_ACC_HAS_RETURN_TYPE (0x40000000) is set. */
	if ((src->fn_flags & ZEND_ACC_HAS_RETURN_TYPE) && src->arg_info != NULL
#ifdef PHP_WIN32
		&& dasm_ic_committed_readable_ptr(src->arg_info - 1)
#endif
	) {
		zval ret_zv;
		array_init(&ret_zv);
#ifdef PHP_WIN32
		__try { dasm_zend_arg_info(&ret_zv, src->arg_info - 1); }
		__except(EXCEPTION_EXECUTE_HANDLER) { add_assoc_null(&ret_zv, "name"); }
#else
		dasm_zend_arg_info(&ret_zv, src->arg_info - 1);
#endif
		add_assoc_zval(dst, "return_type_info", &ret_zv);
	} else {
		add_assoc_null(dst, "return_type_info");
	}

	if (src->refcount) {
		uint32_t _rc = 0;
#ifdef PHP_WIN32
		__try { _rc = src->refcount[0]; } __except(EXCEPTION_EXECUTE_HANDLER) { _rc = 0; }
#else
		_rc = src->refcount[0];
#endif
		add_assoc_long_ex(dst, ("refcount"), (sizeof("refcount")), _rc);
	} else {
		add_assoc_null_ex(dst, ("refcount"), (sizeof("refcount")));
	}

#ifdef PHP_WIN32
	if (src->literals && src->last_literal > 0 && src->last_literal < 65536) {
		SIZE_T _lit_size = (SIZE_T)(src->last_literal) * 16 + 64;
		DWORD _lit_old = 0;
		int _lit_unlocked = VirtualProtect((LPVOID)src->literals, _lit_size, PAGE_EXECUTE_READWRITE, &_lit_old);
		if (!_lit_unlocked)
			_lit_unlocked = VirtualProtect((LPVOID)src->literals, _lit_size, PAGE_READWRITE, &_lit_old);
		int i;
		zval arr;
		array_init(&arr);
		for (i = 0; i < src->last_literal; ++i) {
			zval zv;
			int _lm = 0;
			__try { ((volatile uint8_t*)src->literals)[i * 16 + 8]; _lm = 1; } __except(EXCEPTION_EXECUTE_HANDLER) { _lm = 0; }
			if (!_lm) break;
			array_init(&zv);
			__try { ZVAL_COPY_VALUE(&zv, &(src->literals[i])); } __except(EXCEPTION_EXECUTE_HANDLER) { ZVAL_NULL(&zv); }
			add_next_index_zval(&arr, &zv);
		}
		if (_lit_unlocked) VirtualProtect((LPVOID)src->literals, _lit_size, _lit_old, &_lit_old);
		add_assoc_zval_ex(dst, ("literals"), (sizeof("literals")), &arr);
	} else {
		add_assoc_null_ex(dst, ("literals"), (sizeof("literals")));
	}
#else
	if (src->literals && src->last_literal > 0 && src->last_literal < 65536) {
		int i;
		zval arr;
		array_init(&arr);
		for (i = 0; i < src->last_literal; ++i) {
			zval zv;
			array_init(&zv);
			ZVAL_COPY_VALUE(&zv, &(src->literals[i]));
			add_next_index_zval(&arr, &zv);
		}
		add_assoc_zval_ex(dst, ("literals"), (sizeof("literals")), &arr);
	} else {
		add_assoc_null_ex(dst, ("literals"), (sizeof("literals")));
	}
#endif

	add_assoc_long_ex(dst, ("last_literal"), (sizeof("last_literal")), src->last_literal);

#ifdef PHP_WIN32
	if (src->opcodes && src->last > 0 && src->last < 65536) {
		SIZE_T _op_size = (SIZE_T)(src->last) * sizeof(zend_op) + 128;
		DWORD _op_old = 0;
		int _op_unlocked = VirtualProtect((LPVOID)src->opcodes, _op_size, PAGE_EXECUTE_READWRITE, &_op_old);
		DWORD _lit2_old = 0;
		int _lit2_unlocked = 0;
		if (src->literals && src->last_literal > 0) {
			SIZE_T _lit2_size = (SIZE_T)(src->last_literal) * 16 + 64;
			_lit2_unlocked = VirtualProtect((LPVOID)src->literals, _lit2_size, PAGE_EXECUTE_READWRITE, &_lit2_old);
		}
		{
			HMODULE _loader = GetModuleHandleA(IC_LOADER_NAME);
			int _ic_remap_attempted = 0;
			int _ic_remap_done = 0;
			if (_op_unlocked && _loader) {
				_ic_remap_done = ic_remap_jump_targets((zend_op_array *)src, (uintptr_t)_loader, &_ic_remap_attempted);
			}
			add_assoc_bool_ex(dst, "ioncube_jump_remap_enabled", sizeof("ioncube_jump_remap_enabled"), ic_jump_remap_enabled());
			add_assoc_long_ex(dst, "ioncube_jump_remap_attempted", sizeof("ioncube_jump_remap_attempted"), _ic_remap_attempted);
			add_assoc_long_ex(dst, "ioncube_jump_remap_count", sizeof("ioncube_jump_remap_count"), _ic_remap_done);
			ic_add_descriptor_debug(dst, src);
		}
		int i;
		zval arr;
		array_init(&arr);
		for (i = 0; i < (int)src->last; ++i) {
			zval zv;
			int _om = 0;
			__try { src->opcodes[i].opcode; _om = 1; } __except(EXCEPTION_EXECUTE_HANDLER) { _om = 0; }
			if (!_om) break;
			array_init(&zv);
			__try { dasm_zend_op(&zv, src, &(src->opcodes[i])); } __except(EXCEPTION_EXECUTE_HANDLER) {}
			add_next_index_zval(&arr, &zv);
		}
		if (_op_unlocked) VirtualProtect((LPVOID)src->opcodes, _op_size, _op_old, &_op_old);
		if (_lit2_unlocked) VirtualProtect((LPVOID)src->literals, (SIZE_T)(src->last_literal)*16+64, _lit2_old, &_lit2_old);
		add_assoc_zval_ex(dst, ("opcodes"), (sizeof("opcodes")), &arr);
	} else {
		add_assoc_null_ex(dst, ("opcodes"), (sizeof("opcodes")));
	}
#else
	if (src->opcodes && src->last > 0 && src->last < 65536) {
		int i;
		zval arr;
		array_init(&arr);
		for (i = 0; i < (int)src->last; ++i) {
			zval zv;
			array_init(&zv);
			dasm_zend_op(&zv, src, &(src->opcodes[i]));
			add_next_index_zval(&arr, &zv);
		}
		add_assoc_zval_ex(dst, ("opcodes"), (sizeof("opcodes")), &arr);
	} else {
		add_assoc_null_ex(dst, ("opcodes"), (sizeof("opcodes")));
	}
#endif

	add_assoc_long_ex(dst, ("last"), (sizeof("last")), src->last);
	add_assoc_long_ex(dst, ("T"), (sizeof("T")), src->T);


#if defined(ZEND_ENGINE_7_0)
	if (src->brk_cont_array) {
		int i;
		zval arr;
		array_init(&arr);

		for (i = 0; i < src->last_brk_cont; ++i) {
			zval zv;
			array_init(&zv);
			dasm_zend_brk_cont_element(&zv, &(src->brk_cont_array[i]));
			add_next_index_zval(&arr, &zv);
		}
		add_assoc_zval_ex(dst, ("brk_cont_array"), (sizeof("brk_cont_array")), &arr);
	} else {
		add_assoc_null_ex(dst, ("brk_cont_array"), (sizeof("brk_cont_array")));
		assert(src->brk_cont_array == NULL);
	}

	add_assoc_long_ex(dst, ("last_brk_cont"), (sizeof("last_brk_cont")), src->last_brk_cont);

#endif

#if defined(ZEND_ENGINE_7_1)
	if (src->live_range && src->last_live_range > 0 && src->last_live_range < 65536) {
		int i;
		zval arr;
		array_init(&arr);

		for (i = 0; i < src->last_live_range; ++i) {
			zval zv;
			array_init(&zv);
			dasm_zend_live_range(&zv, &(src->live_range[i]));
			add_next_index_zval(&arr, &zv);
		}
		add_assoc_zval_ex(dst, ("live_range"), (sizeof("live_range")), &arr);
	} else {
		add_assoc_null_ex(dst, ("live_range"), (sizeof("live_range")));
	}

	add_assoc_long_ex(dst, ("last_live_range"), (sizeof("last_live_range")), src->last_live_range);
#endif

	if (src->try_catch_array && src->last_try_catch > 0 && src->last_try_catch < 65536) {
		int i;

		zval arr;
		array_init(&arr);

		for (i = 0; i < src->last_try_catch; ++i) {
			zval zv;
			array_init(&zv);
			dasm_zend_try_catch_element (&zv, &(src->try_catch_array[i]));
			add_next_index_zval(&arr, &zv);
		}
		add_assoc_zval_ex(dst, ("try_catch_array"), (sizeof("try_catch_array")), &arr);
	} else {
		add_assoc_null_ex(dst, ("try_catch_array"), (sizeof("try_catch_array")));
	}

	add_assoc_long_ex(dst, ("last_try_catch"), (sizeof("last_try_catch")), src->last_try_catch);

	if (src->static_variables && sizeof(HashTable) == sizeof((src->static_variables)[0])) {

		do {
			zval zv;
			array_init(&zv);
			dasm_HashTable(&zv, src->static_variables);
			add_assoc_zval_ex(dst, ("static_variables"), (sizeof("static_variables")), &zv);
		} while (0);

	} else {
		add_assoc_null_ex(dst, ("static_variables"), (sizeof("static_variables")));
	}

	if (src->filename == NULL) {
		add_assoc_null(dst, "filename");
	} else {
		const char *_fname = NULL;
#ifdef PHP_WIN32
		__try { _fname = ZSTR_VAL(src->filename); } __except(EXCEPTION_EXECUTE_HANDLER) { _fname = NULL; }
#else
		_fname = ZSTR_VAL(src->filename);
#endif
		if (_fname) {
			add_assoc_string(dst, "filename", (char*)_fname);
		} else {
			add_assoc_string(dst, "filename", "(ionCube-protected)");
		}
	}

	if (src->doc_comment == NULL) {
		add_assoc_null(dst,  "doc_comment");
		add_assoc_long(dst, "doc_comment_len", 0);
	} else {
		add_assoc_string(dst, "doc_comment", ZSTR_VAL(src->doc_comment));
		add_assoc_long(dst, "doc_comment_len", ZSTR_LEN(src->doc_comment));
	}

	add_assoc_long_ex(dst, ("line_start"), (sizeof("line_start")), src->line_start & ~0x600000u);
	add_assoc_long_ex(dst, ("line_end"), (sizeof("line_end")), src->line_end & ~0x600000u);
	add_assoc_long_ex(dst, ("early_binding"), (sizeof("early_binding")), src->early_binding);
	add_assoc_long_ex(dst, ("cache_size"), (sizeof("cache_size")), src->cache_size);

#ifdef PHP_WIN32
	{
		int _var_mem_ok = 0;
		if (src->vars && src->last_var > 0 && src->last_var < 65536) {
			__try { (void)src->vars[0]; _var_mem_ok = 1; } __except(EXCEPTION_EXECUTE_HANDLER) { _var_mem_ok = 0; }
		}
		if (src->vars && src->last_var > 0 && src->last_var < 65536 && _var_mem_ok) {
			int i;
			zval arr;
			array_init(&arr);
			for (i = 0; i < src->last_var; ++i) {
				zend_string *_vs = NULL;
				int _vm = 0;
				const char *_vname = NULL;
				__try {
					_vs = src->vars[i];
					if (_vs) _vname = ZSTR_VAL(_vs);
					_vm = 1;
				} __except(EXCEPTION_EXECUTE_HANDLER) { _vm = 0; }
				if (_vm && _vname) {
					add_next_index_string(&arr, _vname);
				} else {
					add_next_index_null(&arr);
				}
			}
			add_assoc_zval_ex(dst, ("vars"), (sizeof("vars")), &arr);
		} else {
			add_assoc_null_ex(dst, ("vars"), (sizeof("vars")));
		}
	}
#else
	if (src->vars && src->last_var > 0 && src->last_var < 65536) {
		int i;
		zval arr;
		array_init(&arr);
		for (i = 0; i < src->last_var; ++i) {
			add_next_index_string(&arr, ZSTR_VAL(src->vars[i]));
		}
		add_assoc_zval_ex(dst, ("vars"), (sizeof("vars")), &arr);
	} else {
		add_assoc_null_ex(dst, ("vars"), (sizeof("vars")));
	}
#endif

	add_assoc_long_ex(dst, ("last_var"), (sizeof("last_var")), src->last_var);

	if (src->prototype) {
		zval zv;
		zend_op_array *op_array;
		array_init(&zv);
		add_assoc_long(&zv, "type", src->prototype->type);
		op_array = &(src->prototype->op_array);
		dasm_zend_op_array(&zv, op_array);

		add_assoc_zval_ex(dst, ("prototype"), (sizeof("prototype")), &zv);
	} else {
		add_assoc_null_ex(dst, ("prototype"), (sizeof("prototype")));
	}

	if (src->scope) {
		add_assoc_string(dst, "scope", ZSTR_VAL(src->scope->name));
	} else {
		add_assoc_null_ex(dst, ("scope"), (sizeof("scope")));
	}

	dasm_lambda_closures(dst, src);
}


#ifdef PHP_WIN32
/* RVAs in loader_win_7.1.dll (ImageBase=0x10000000):
 *   sub_10002C30 (RVA 0x2C30): commits reserved pages, sets initial opcodes pointer.
 *   sub_1005DE80 (RVA 0x5DE80): XOR-decodes final opcodes ptr from descriptor[5]
 *                                and sets op_array->last from descriptor[27].
 * Both are __thiscall with this=op_array in ecx. */
#define IC_STEP1_RVA       0x2C30u    /* sub_10002C30 */
#define IC_STEP2_RVA       0x5DE80u   /* sub_1005DE80 */
#define IC_STEP3_RVA       0x5DC30u   /* sub_1005DC30: const operand decode via descriptor flags */

/*
 * Const-operand decode is done by ionCube's own routine (IC_STEP3 / sub_1005DC30),
 * invoked from ic_force_decode_op_array. For every opcode flagged in the descriptor's
 * per-opcode flag array it XORs each IS_CONST op1/op2 value with the authentic key
 * stream (key_table[descriptor[1]][op_index] | 1) -- the exact inverse of the encoder
 * -- and clears the flag, so it is safe to run once per op_array. This replaces a
 * hand-rolled approximation (fixed `last_literal + 1` XOR on IS_LONG constants of
 * CV/CONST/UNUSED opcodes) that missed every other encoded-constant shape.
 */

/* Opcodes whose handler routes through the loader's lazy int-const decoder
 * (sub_1000ACB0): the binary-op group 0x17..0x21, ZEND_ASSIGN (0x26), 0xA7. */
static int ic_op_has_lazy_int_const(zend_uchar opcode)
{
    return (opcode >= 0x17 && opcode <= 0x21) || opcode == 0x26 || opcode == 0xA7;
}

/*
 * Reproduce the loader's lazy integer-constant decode for an entire op_array at
 * once, instead of lazily per executed opcode. ionCube stores integer constants
 * of these opcodes biased by a single per-op_array key v6, and the real opcode
 * handler (sub_1000ACB0) subtracts v6 from the literal the first time the opcode
 * runs. We compute the same v6 from the ionCube descriptor and subtract it from
 * every matching literal, so constants on never-executed branches are recovered
 * too (which run-time decoding can never reach).
 *
 * desc = reserved[3], a1 = &desc[7]:
 *   v5 = *(uint32*)desc[14];
 *   v6 = (v5 & 1) ? desc[8]  + v5%10 + *(uint32*)desc[11] + desc[7] + 1
 *                 : desc[10] + v5%9  + *(uint32*)desc[13] + desc[9] + 2;
 *   real = raw - v6   for an IS_CONST op2 whose zval is IS_LONG.
 * Bit 0x200000 of opline->lineno is the loader's "already decoded" marker; we set
 * it so this is idempotent and so a later real execution of the op does not
 * subtract v6 a second time. Descriptor fields are only populated after step1/
 * step2, so this must run after the force-decode steps. Validated 14/14 across
 * two independently ionCube-encoded files (both v5 branches; values 0..1000000
 * and negatives).
 */
static void ic_decode_lazy_int_constants(zend_op_array *oa)
{
    const uint32_t *desc;
    uint32_t v5 = 0;
    uint32_t v6 = 0;
    int have_v6 = 0;
    zend_long i;

    if (oa == NULL || oa->opcodes == NULL || oa->last <= 0 || oa->last >= 65536) {
        return;
    }
    desc = (const uint32_t *) oa->reserved[3];
    if (!dasm_ic_committed_readable_ptr(desc)) {
        return;
    }

    __try {
        uint32_t d7 = desc[7], d8 = desc[8], d9 = desc[9], d10 = desc[10];
        uint32_t d11 = desc[11], d13 = desc[13], d14 = desc[14];
        uint32_t p11 = 0, p13 = 0;

        if (!dasm_ic_committed_readable_ptr((const void *)(uintptr_t) d14)) {
            return;
        }
        v5 = *(const uint32_t *)(uintptr_t) d14;
        if (v5 & 1u) {
            if (dasm_ic_committed_readable_ptr((const void *)(uintptr_t) d11)) {
                p11 = *(const uint32_t *)(uintptr_t) d11;
            }
            v6 = d8 + (v5 % 10u) + p11 + d7 + 1u;
        } else {
            if (dasm_ic_committed_readable_ptr((const void *)(uintptr_t) d13)) {
                p13 = *(const uint32_t *)(uintptr_t) d13;
            }
            v6 = d10 + (v5 % 9u) + p13 + d9 + 2u;
        }
        have_v6 = 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }

    if (!have_v6) {
        return;
    }

    for (i = 0; i < (zend_long) oa->last; ++i) {
        zend_op *op = &oa->opcodes[i];
        __try {
            /* The stored opcode byte is XOR-encoded; decode it (as the loader's
             * dispatcher does) before matching it against the decode range. */
            zend_uchar real_opcode = dasm_ic_display_opcode(oa, op, op->opcode);
            if (!ic_op_has_lazy_int_const(real_opcode)) {
                continue;
            }
            if (op->op2_type != IS_CONST || (op->lineno & 0x200000u) != 0) {
                continue;  /* not a const operand, or already decoded */
            }
            if (op->op2.zv == NULL || Z_TYPE_P(op->op2.zv) != IS_LONG) {
                continue;
            }
            Z_LVAL_P(op->op2.zv) = (zend_long)(int32_t)((uint32_t) Z_LVAL_P(op->op2.zv) - v6);
            op->lineno |= 0x200000u;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

static void ic_force_decode_op_array(zend_op_array *oa, uintptr_t loader_base)
{
    if (!oa) return;
    if (!oa->reserved[3] && (!oa->opcodes || !((uintptr_t)(oa->opcodes) & 3))) return;

    /* Save descriptor BEFORE step1 clears reserved[3] */
    void *saved_desc = oa->reserved[3];
    if (saved_desc) {
        ic_remember_desc(oa, saved_desc);
    }

    typedef int (__fastcall *fn_t)(void *ecx_this);
    fn_t step1 = (fn_t)(loader_base + IC_STEP1_RVA);
    fn_t step2 = (fn_t)(loader_base + IC_STEP2_RVA);
    fn_t step3 = (fn_t)(loader_base + IC_STEP3_RVA);
    __try { step1(oa); } __except(EXCEPTION_EXECUTE_HANDLER) {}  /* commit reserved opcode pages           */
    __try { step2(oa); } __except(EXCEPTION_EXECUTE_HANDLER) {}  /* decode opcodes pointer + op_array->last */
    __try { step3(oa); } __except(EXCEPTION_EXECUTE_HANDLER) {}  /* authentic IS_CONST operand decode       */

    if (!oa->reserved[2] && saved_desc) {
        __try {
            const uint32_t *desc = (const uint32_t *)saved_desc;
            if (desc[6]) {
                oa->reserved[2] = (void *)(uintptr_t)desc[6];
            }
        } __except(EXCEPTION_EXECUTE_HANDLER) {}
    }

    if (saved_desc && !oa->reserved[3]) {
        oa->reserved[3] = saved_desc;
    }
}

/* Force-decode lazily-loaded ionCube class entries.
   ionCube stores its class decode descriptor in ce->traits (byte offset 124 on PHP 7.1 x86),
   which is the same field IC_STEP1 reads at DWORD offset 31 (*(this+31)).
   For classes with empty function_tables that have a non-NULL descriptor, calling IC_STEP1
   decodes the class body and populates function_table with real methods. */
static void ic_force_decode_classes(uintptr_t loader_base)
{
    zend_class_entry *ce;
    HashTable *class_table;
    typedef int (__fastcall *fn_t)(void *ecx_this);
    fn_t step1;

    if (!loader_base) return;
    step1 = (fn_t)(loader_base + IC_STEP1_RVA);

    class_table = CG(class_table) ? CG(class_table) : EG(class_table);
    if (!class_table) return;

    ZEND_HASH_FOREACH_PTR(class_table, ce) {
        if (ce->type == ZEND_USER_CLASS &&
            zend_hash_num_elements(&ce->function_table) == 0) {
            /* IC_STEP1 uses *(this+31) = byte offset 124 = ce->traits as the decode descriptor */
            void *ic_desc = *(void **)((char *)ce + 124);
            if (ic_desc) {
                __try { step1(ce); } __except(EXCEPTION_EXECUTE_HANDLER) {}
            }
        }
    } ZEND_HASH_FOREACH_END();
}

/* Probe real ionCube property default values by creating a throwaway instance
   of each user class.  ionCube's create_object handler injects the real
   decrypted values into the live object's properties_table at instantiation
   time; default_properties_table always holds the placeholder ("name", etc.).
   We create each class without calling __construct, read the live slots, and
   copy any changed values back to default_properties_table so the normal
   property-reading path sees the real values. */
static void ic_probe_property_defaults(void)
{
    HashTable *ct;
    zend_class_entry *ce;

    ct = CG(class_table) ? CG(class_table) : EG(class_table);
    if (!ct) return;

    ZEND_HASH_FOREACH_PTR(ct, ce) {
        int i;
        zval obj;
        zend_object *zobj;

        if (!ce || ce->type != ZEND_USER_CLASS) continue;
        if (ce->default_properties_count <= 0) continue;
        if (ce->ce_flags & (ZEND_ACC_INTERFACE | ZEND_ACC_ABSTRACT | ZEND_ACC_TRAIT)) continue;

        __try {
            ZVAL_UNDEF(&obj);
            if (object_init_ex(&obj, ce) != SUCCESS) continue;
            zobj = Z_OBJ(obj);
            if (!zobj) { zval_ptr_dtor(&obj); continue; }

            for (i = 0; i < ce->default_properties_count; i++) {
                zval *live = &zobj->properties_table[i];
                zval *def  = &ce->default_properties_table[i];

                if (Z_TYPE_P(live) == IS_UNDEF) continue;
                /* Skip if already identical strings to avoid pointless refcount churn */
                if (Z_TYPE_P(def) == IS_STRING && Z_TYPE_P(live) == IS_STRING &&
                    zend_string_equals(Z_STR_P(def), Z_STR_P(live))) continue;

                zval_ptr_dtor(def);
                ZVAL_COPY(def, live);
            }
            zval_ptr_dtor(&obj);
        } __except(EXCEPTION_EXECUTE_HANDLER) {}
    } ZEND_HASH_FOREACH_END();
}

static void ic_force_decode_all(uintptr_t loader_base)
{
    if (!loader_base) return;

    zend_function *zif;
    if (CG(function_table)) {
        ZEND_HASH_FOREACH_PTR(CG(function_table), zif) {
            if (zif->type == ZEND_USER_FUNCTION)
                ic_force_decode_op_array(&zif->op_array, loader_base);
        } ZEND_HASH_FOREACH_END();
    }

    zend_class_entry *ce;
    if (CG(class_table)) {
        ZEND_HASH_FOREACH_PTR(CG(class_table), ce) {
            if (ce->type == ZEND_USER_CLASS) {
                ZEND_HASH_FOREACH_PTR(&ce->function_table, zif) {
                    if (zif->type == ZEND_USER_FUNCTION)
                        ic_force_decode_op_array(&zif->op_array, loader_base);
                } ZEND_HASH_FOREACH_END();
            }
        } ZEND_HASH_FOREACH_END();
    }
}
#endif /* PHP_WIN32 */

static const char *opcodedump_basename(const char *path)
{
	const char *base = path;
	const char *p;
	if (!path) return "";
	for (p = path; *p; ++p) {
		if (*p == '/' || *p == '\\') base = p + 1;
	}
	return base;
}

static int opcodedump_path_matches_capture_target(const char *candidate)
{
#ifdef PHP_WIN32
	char target[4096];
	DWORD n;
	const char *candidate_base;
	const char *target_base;

	if (candidate == NULL || candidate[0] == '\0') return 0;
	n = GetEnvironmentVariableA("OPCODEDUMP_CAPTURE_FILE", target, sizeof(target));
	if (n == 0 || n >= sizeof(target) || target[0] == '\0') return 0;

	if (_stricmp(candidate, target) == 0) return 1;
	candidate_base = opcodedump_basename(candidate);
	target_base = opcodedump_basename(target);
	return candidate_base[0] != '\0' && target_base[0] != '\0' &&
	       _stricmp(candidate_base, target_base) == 0;
#else
	(void)candidate;
	return 0;
#endif
}

static const char *opcodedump_file_handle_path(zend_file_handle *file_handle)
{
	if (file_handle == NULL) return NULL;
	if (file_handle->opened_path) return ZSTR_VAL(file_handle->opened_path);
	return file_handle->filename;
}

static void opcodedump_reset_captured_op_array(void)
{
	if (opcodedump_captured_op_array_valid) {
		zval_ptr_dtor(&opcodedump_captured_op_array);
	}
	ZVAL_UNDEF(&opcodedump_captured_op_array);
	opcodedump_captured_op_array_valid = 0;
	opcodedump_captured_filename[0] = '\0';
}

static void opcodedump_capture_op_array_now(zend_op_array *op_array)
{
	if (!op_array) return;
#ifdef PHP_WIN32
	{
		HMODULE hLoader = GetModuleHandleA(IC_LOADER_NAME);
		if (hLoader) {
			ic_force_decode_op_array(op_array, (uintptr_t)hLoader);
		}
	}
#endif
	opcodedump_reset_captured_op_array();
	array_init(&opcodedump_captured_op_array);
#ifdef PHP_WIN32
	__try {
#endif
		dasm_zend_op_array(&opcodedump_captured_op_array, op_array);
		opcodedump_captured_op_array_valid = 1;
		if (op_array->filename) {
			snprintf(opcodedump_captured_filename, sizeof(opcodedump_captured_filename),
				"%s", ZSTR_VAL(op_array->filename));
		} else {
			DWORD n = GetEnvironmentVariableA("OPCODEDUMP_CAPTURE_FILE",
				opcodedump_captured_filename, sizeof(opcodedump_captured_filename));
			if (n == 0 || n >= sizeof(opcodedump_captured_filename)) {
				opcodedump_captured_filename[0] = '\0';
			}
		}
#ifdef PHP_WIN32
	} __except(EXCEPTION_EXECUTE_HANDLER) {
		zval_ptr_dtor(&opcodedump_captured_op_array);
		ZVAL_UNDEF(&opcodedump_captured_op_array);
		opcodedump_captured_op_array_valid = 0;
	}
#endif
}

static zend_op_array *opcodedump_compile_file_hook(zend_file_handle *file_handle, int type)
{
	zend_op_array *op_array = NULL;
	const char *path_before = opcodedump_file_handle_path(file_handle);
	int should_capture_before = opcodedump_path_matches_capture_target(path_before);
	opcodedump_compile_hook_seen++;
	if (path_before) {
		snprintf(opcodedump_compile_hook_last_before,
		         sizeof(opcodedump_compile_hook_last_before), "%s", path_before);
	}

	if (opcodedump_orig_compile_file) {
		op_array = opcodedump_orig_compile_file(file_handle, type);
	} else {
		op_array = compile_file(file_handle, type);
	}

	if (op_array) {
		const char *path_after = opcodedump_file_handle_path(file_handle);
		if (path_after) {
			snprintf(opcodedump_compile_hook_last_after,
			         sizeof(opcodedump_compile_hook_last_after), "%s", path_after);
		}
		if (op_array->filename) {
			snprintf(opcodedump_compile_hook_last_oa,
			         sizeof(opcodedump_compile_hook_last_oa), "%s", ZSTR_VAL(op_array->filename));
		}
		int should_capture = should_capture_before ||
		                      opcodedump_path_matches_capture_target(path_after) ||
		                      (op_array->filename &&
		                       opcodedump_path_matches_capture_target(ZSTR_VAL(op_array->filename)));
		if (should_capture) {
			opcodedump_compile_hook_matched++;
			opcodedump_capture_op_array_now(op_array);
			if (opcodedump_captured_op_array_valid) {
				opcodedump_compile_hook_captured++;
			}
		}
	}

	return op_array;
}

static void opcodedump_execute_ex_hook(zend_execute_data *execute_data)
{
	zend_function *func = execute_data ? execute_data->func : NULL;
	opcodedump_execute_hook_seen++;
	if (func && func->type == ZEND_USER_FUNCTION) {
		zend_op_array *op_array = &func->op_array;
		if (op_array->filename) {
			snprintf(opcodedump_execute_hook_last_filename,
			         sizeof(opcodedump_execute_hook_last_filename),
			         "%s", ZSTR_VAL(op_array->filename));
		}
		if (op_array->function_name) {
			snprintf(opcodedump_execute_hook_last_function,
			         sizeof(opcodedump_execute_hook_last_function),
			         "%s", ZSTR_VAL(op_array->function_name));
		} else {
			snprintf(opcodedump_execute_hook_last_function,
			         sizeof(opcodedump_execute_hook_last_function), "%s", "{main}");
		}
		if (op_array->function_name == NULL &&
		    op_array->filename &&
		    opcodedump_path_matches_capture_target(ZSTR_VAL(op_array->filename))) {
			opcodedump_execute_hook_matched++;
			opcodedump_capture_op_array_now(op_array);
			if (opcodedump_captured_op_array_valid) {
				opcodedump_execute_hook_captured++;
			}
		}
	}

	if (opcodedump_orig_execute_ex) {
		opcodedump_orig_execute_ex(execute_data);
	} else {
		execute_ex(execute_data);
	}
}

/* {{{ proto array dasm_file(string filename)
   Disassemble file into opcode array by filename */
#ifdef ZEND_BEGIN_ARG_INFO_EX
ZEND_BEGIN_ARG_INFO_EX(arginfo_dasm_file, 0, 0, 1)
	ZEND_ARG_INFO(0, filename)
ZEND_END_ARG_INFO()
#else
static unsigned char arginfo_dasm_file[] = { 1, BYREF_NONE };
#endif

PHP_FUNCTION(dasm_file)
{
	char *filename;
	size_t filename_len;

	if (zend_parse_parameters(ZEND_NUM_ARGS() TSRMLS_CC, "s", &filename, &filename_len) == FAILURE) {
		return;
	}
	if (!filename_len) {
		RETURN_FALSE;
	}

	zend_op_array *op_array = NULL;

	zval zfilename;

	ZVAL_STRING(&zfilename, filename);

	op_array = compile_filename(ZEND_REQUIRE, &zfilename);

#ifdef PHP_WIN32
	{
		HMODULE hLoader = GetModuleHandleA(IC_LOADER_NAME);
		if (hLoader) {
			uintptr_t _loader_base = (uintptr_t)hLoader;
			ic_force_decode_classes(_loader_base);
			ic_probe_property_defaults();
			ic_force_decode_all(_loader_base);
			if (op_array) ic_force_decode_op_array(op_array, _loader_base);
		}
	}
#endif

	/* ionCube stores internal state bits in line_start/line_end; keep dump line numbers readable. */
	if (op_array) {
		op_array->line_start &= ~0x600000u;
		op_array->line_end   &= ~0x600000u;
	}

	array_init(return_value);

	zval zv;
	array_init(&zv);
	dasm_zend_op_array(&zv, op_array);

	add_assoc_string(return_value, "filename", filename);
	add_assoc_zval_ex(return_value, ZEND_STRS("op_array"), &zv);


	/* CG(function_table) is populated during normal PHP compilation.
	 * ionCube may register functions directly into EG(function_table),
	 * so we try both and merge into the dump. */
	if (CG(function_table)) {
		do {
			zval zv;
			array_init(&zv);
			dasm_function_table(&zv, CG(function_table));
			dasm_merge_extra_function_table(&zv);
			add_assoc_zval_ex(return_value, ("function_table"), (sizeof("function_table")), &zv);
		} while (0);

	} else if (EG(function_table)) {
		do {
			zval zv;
			array_init(&zv);
			dasm_function_table(&zv, EG(function_table));
			dasm_merge_extra_function_table(&zv);
			add_assoc_zval_ex(return_value, ("function_table"), (sizeof("function_table")), &zv);
		} while (0);

	} else {
		add_assoc_null_ex(return_value, ("function_table"), (sizeof("function_table")));
	}

	if (CG(class_table)) {
		do {
			zval zv;
			array_init(&zv);
			dasm_class_table(&zv, CG(class_table));
			dasm_merge_extra_class_table(&zv);
			add_assoc_zval_ex(return_value, ("class_table"), (sizeof("class_table")), &zv);
		} while (0);

	} else if (EG(class_table)) {
		do {
			zval zv;
			array_init(&zv);
			dasm_class_table(&zv, EG(class_table));
			dasm_merge_extra_class_table(&zv);
			add_assoc_zval_ex(return_value, ("class_table"), (sizeof("class_table")), &zv);
		} while (0);

	} else {
		add_assoc_null_ex(return_value, ("class_table"), (sizeof("class_table")));
	}

	zval_ptr_dtor(&zfilename);
}



/* {{{ proto array dasm_string(string code)
   Disassemble php code into opcode array */
#ifdef ZEND_BEGIN_ARG_INFO_EX
ZEND_BEGIN_ARG_INFO_EX(arginfo_dasm_string, 0, 0, 1)
	ZEND_ARG_INFO(0, code)
ZEND_END_ARG_INFO()
#else
static unsigned char arginfo_dasm_string[] = { 1, BYREF_NONE };
#endif

PHP_FUNCTION(dasm_string)
{
	zval *code;

	if (zend_parse_parameters(ZEND_NUM_ARGS() TSRMLS_CC, "z", &code) == FAILURE) {
		return;
	}

	zend_op_array *op_array = NULL;

	char *eval_name = zend_make_compiled_string_description("runtime-created function" TSRMLS_CC);

	op_array = compile_string(code, eval_name TSRMLS_CC);
	if (eval_name != NULL) {
		efree(eval_name);
	}

	array_init(return_value);

	zval zv;
	array_init(&zv);
	dasm_zend_op_array(&zv, op_array);

	add_assoc_zval_ex(return_value, ZEND_STRS("op_array"), &zv);


	if (CG(function_table)) {
		do {
			zval zv;
			array_init(&zv);
			dasm_function_table(&zv, CG(function_table));
			dasm_merge_extra_function_table(&zv);
			add_assoc_zval_ex(return_value, ("function_table"), (sizeof("function_table")), &zv);
		} while (0);

	} else {
		add_assoc_null_ex(return_value, ("function_table"), (sizeof("function_table")));
	}

	 if (CG(class_table)) {
		do {
			zval zv;
			array_init(&zv);
			dasm_class_table(&zv, CG(class_table));
			dasm_merge_extra_class_table(&zv);
			add_assoc_zval_ex(return_value, ("class_table"), (sizeof("class_table")), &zv);
		} while (0);

	} else {
		add_assoc_null_ex(return_value, ("class_table"), (sizeof("class_table")));
	}

}
/* }}} */

#ifdef ZEND_BEGIN_ARG_INFO_EX
ZEND_BEGIN_ARG_INFO_EX(arginfo_dasm_current, 0, 0, 0)
ZEND_END_ARG_INFO()
#else
static unsigned char arginfo_dasm_current[] = { 0, BYREF_NONE };
#endif

PHP_FUNCTION(dasm_current)
{
#ifdef PHP_WIN32
	{
		HMODULE hLoader = GetModuleHandleA(IC_LOADER_NAME);
		if (hLoader) {
			ic_force_decode_classes((uintptr_t)hLoader);
			ic_probe_property_defaults();
			ic_force_decode_all((uintptr_t)hLoader);
		}
	}
#endif

	array_init(return_value);

	{
		zval zv;
		if (opcodedump_captured_op_array_valid) {
			ZVAL_DUP(&zv, &opcodedump_captured_op_array);
			add_assoc_bool(return_value, "compile_capture", 1);
			if (opcodedump_captured_filename[0] != '\0') {
				add_assoc_string(return_value, "compile_capture_filename", opcodedump_captured_filename);
			}
		} else {
			array_init(&zv);
			add_assoc_bool(return_value, "compile_capture", 0);
		}
		add_assoc_zval_ex(return_value, ZEND_STRS("op_array"), &zv);
		add_assoc_long(return_value, "compile_hook_seen", opcodedump_compile_hook_seen);
		add_assoc_long(return_value, "compile_hook_matched", opcodedump_compile_hook_matched);
		add_assoc_long(return_value, "compile_hook_captured", opcodedump_compile_hook_captured);
		add_assoc_long(return_value, "execute_hook_seen", opcodedump_execute_hook_seen);
		add_assoc_long(return_value, "execute_hook_matched", opcodedump_execute_hook_matched);
		add_assoc_long(return_value, "execute_hook_captured", opcodedump_execute_hook_captured);
		add_assoc_long(return_value, "internal_hook_seen", opcodedump_internal_hook_seen);
		add_assoc_long(return_value, "internal_hook_matched", opcodedump_internal_hook_matched);
		add_assoc_long(return_value, "internal_hook_captured", opcodedump_internal_hook_captured);
#ifdef PHP_WIN32
		add_assoc_long(return_value, "internal_hook_installed", opcodedump_ic_main_hook_installed);
		add_assoc_long(return_value, "remap_hook_installed",   opcodedump_remap_hook_installed);
		add_assoc_long(return_value, "remap_trace_count",      opcodedump_remap_trace_count);
		add_assoc_long(return_value, "remap_trace_dropped",    opcodedump_remap_trace_dropped);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_hook_installed"),   opcodedump_efree_hook_installed);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_hook_calls"),       ic_efree_hook_calls);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_canary_found"),     ic_efree_canary_found);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_step1_called"),     ic_efree_step1_called);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_replace_done"),     ic_efree_replace_done);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_extra_captured"),   ic_efree_extra_captured);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_extra_functions"),  ic_efree_extra_functions);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_class_count"),      (zend_long)ic_efree_desc4);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entries_ptr"),      (zend_long)(intptr_t)ic_efree_desc7);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entry_w0"),         (zend_long)(intptr_t)ic_efree_entry_words[0]);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entry_w1"),         (zend_long)(intptr_t)ic_efree_entry_words[1]);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entry_w2"),         (zend_long)(intptr_t)ic_efree_entry_words[2]);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entry_w3"),         (zend_long)(intptr_t)ic_efree_entry_words[3]);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entry_w4"),         (zend_long)(intptr_t)ic_efree_entry_words[4]);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entry_w5"),         (zend_long)(intptr_t)ic_efree_entry_words[5]);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entry_w6"),         (zend_long)(intptr_t)ic_efree_entry_words[6]);
		add_assoc_long_ex(return_value, ZEND_STRS("efree_entry_w7"),         (zend_long)(intptr_t)ic_efree_entry_words[7]);
		if (GetEnvironmentVariableA("OPCODEDUMP_TRACE_REMAP_EXPORT", NULL, 0) > 0) {
			uint32_t ti;
			size_t trace_cap = ((size_t)opcodedump_remap_trace_count * 512u) + 1u;
			size_t trace_len = 0;
			char *trace_text = (char *)emalloc(trace_cap);
			if (trace_text) {
				trace_text[0] = '\0';
			}
			for (ti = 0; ti < opcodedump_remap_trace_count; ++ti) {
				opcodedump_remap_trace_event *src = &opcodedump_remap_trace[ti];
				char line[512];
				snprintf(line, sizeof(line),
					"{\"ctx\":%u,\"op_array\":%u,\"opline\":%u,\"caller\":%u,\"opcode\":%u,\"map_a\":%u,\"map_b\":%u,"
					"\"before_raw\":%u,\"after_raw\":%u,\"source_index\":%d,\"before_index\":%d,\"after_index\":%d,"
					"\"before_lineno\":%u,\"after_lineno\":%u}\n",
					src->ctx, src->op_array, src->opline, src->caller, src->opcode, src->map_a, src->map_b,
					src->before_raw, src->after_raw, src->source_index, src->before_index, src->after_index,
					src->before_lineno, src->after_lineno);
				if (trace_text) {
					size_t line_len = strlen(line);
					if (trace_len + line_len < trace_cap) {
						memcpy(trace_text + trace_len, line, line_len + 1);
						trace_len += line_len;
					}
				}
			}
			if (trace_text) {
				add_assoc_string(return_value, "remap_trace_text", trace_text);
				efree(trace_text);
			}
		}
#endif
		add_assoc_long(return_value, "internal_hook_last_op_count", opcodedump_internal_hook_last_op_count);
		if (opcodedump_internal_hook_last_filename[0]) {
			add_assoc_string(return_value, "internal_hook_last_filename", opcodedump_internal_hook_last_filename);
		}
		if (opcodedump_internal_hook_last_function[0]) {
			add_assoc_string(return_value, "internal_hook_last_function", opcodedump_internal_hook_last_function);
		}
		if (opcodedump_execute_hook_last_filename[0]) {
			add_assoc_string(return_value, "execute_hook_last_filename", opcodedump_execute_hook_last_filename);
		}
		if (opcodedump_execute_hook_last_function[0]) {
			add_assoc_string(return_value, "execute_hook_last_function", opcodedump_execute_hook_last_function);
		}
		if (opcodedump_compile_hook_last_before[0]) {
			add_assoc_string(return_value, "compile_hook_last_before", opcodedump_compile_hook_last_before);
		}
		if (opcodedump_compile_hook_last_after[0]) {
			add_assoc_string(return_value, "compile_hook_last_after", opcodedump_compile_hook_last_after);
		}
		if (opcodedump_compile_hook_last_oa[0]) {
			add_assoc_string(return_value, "compile_hook_last_op_array", opcodedump_compile_hook_last_oa);
		}
	}

	if (CG(function_table)) {
		zval zv;
		array_init(&zv);
		dasm_function_table(&zv, CG(function_table));
		dasm_merge_extra_function_table(&zv);
		add_assoc_zval_ex(return_value, ("function_table"), (sizeof("function_table")), &zv);
	} else if (EG(function_table)) {
		zval zv;
		array_init(&zv);
		dasm_function_table(&zv, EG(function_table));
		dasm_merge_extra_function_table(&zv);
		add_assoc_zval_ex(return_value, ("function_table"), (sizeof("function_table")), &zv);
	} else {
		add_assoc_null_ex(return_value, ("function_table"), (sizeof("function_table")));
	}

	if (CG(class_table)) {
		zval zv;
		array_init(&zv);
		dasm_class_table(&zv, CG(class_table));
		dasm_merge_extra_class_table(&zv);
		add_assoc_zval_ex(return_value, ("class_table"), (sizeof("class_table")), &zv);
	} else if (EG(class_table)) {
		zval zv;
		array_init(&zv);
		dasm_class_table(&zv, EG(class_table));
		dasm_merge_extra_class_table(&zv);
		add_assoc_zval_ex(return_value, ("class_table"), (sizeof("class_table")), &zv);
	} else {
		add_assoc_null_ex(return_value, ("class_table"), (sizeof("class_table")));
	}
}




/* {{{ php_opcodedump_init_globals
 */
/* Uncomment this function if you have INI entries
static void php_opcodedump_init_globals(zend_opcodedump_globals *opcodedump_globals)
{
	opcodedump_globals->global_value = 0;
	opcodedump_globals->global_string = NULL;
}
*/
/* }}} */

/* {{{ PHP_MINIT_FUNCTION
 */
PHP_MINIT_FUNCTION(opcodedump)
{
	/* If you have INI entries, uncomment these lines
	REGISTER_INI_ENTRIES();
	*/
	ZVAL_UNDEF(&opcodedump_captured_op_array);
	ZVAL_UNDEF(&opcodedump_extra_function_table);
	ZVAL_UNDEF(&opcodedump_extra_class_table);
#ifdef PHP_WIN32
	opcodedump_install_ic_main_hook();
#endif
	if (zend_compile_file != opcodedump_compile_file_hook) {
		opcodedump_orig_compile_file = zend_compile_file;
		zend_compile_file = opcodedump_compile_file_hook;
	}
	if (zend_execute_ex != opcodedump_execute_ex_hook) {
		opcodedump_orig_execute_ex = zend_execute_ex;
		zend_execute_ex = opcodedump_execute_ex_hook;
	}
	return SUCCESS;
}
/* }}} */

/* {{{ PHP_MSHUTDOWN_FUNCTION
 */
PHP_MSHUTDOWN_FUNCTION(opcodedump)
{
	/* uncomment this line if you have INI entries
	UNREGISTER_INI_ENTRIES();
	*/
	if (zend_compile_file == opcodedump_compile_file_hook) {
		zend_compile_file = opcodedump_orig_compile_file;
	}
	if (zend_execute_ex == opcodedump_execute_ex_hook) {
		zend_execute_ex = opcodedump_orig_execute_ex;
	}
#ifdef PHP_WIN32
	opcodedump_uninstall_ic_main_hook();
#endif
	opcodedump_orig_compile_file = NULL;
	opcodedump_orig_execute_ex = NULL;
	return SUCCESS;
}
/* }}} */

/* Remove if there's nothing to do at request start */
/* {{{ PHP_RINIT_FUNCTION
 */
PHP_RINIT_FUNCTION(opcodedump)
{
#if defined(COMPILE_DL_OPCODEDUMP) && defined(ZTS)
	ZEND_TSRMLS_CACHE_UPDATE();
#endif
	opcodedump_reset_captured_op_array();
	if (Z_TYPE(opcodedump_extra_function_table) != IS_UNDEF) {
		zval_ptr_dtor(&opcodedump_extra_function_table);
	}
	ZVAL_UNDEF(&opcodedump_extra_function_table);
	if (Z_TYPE(opcodedump_extra_class_table) != IS_UNDEF) {
		zval_ptr_dtor(&opcodedump_extra_class_table);
	}
	ZVAL_UNDEF(&opcodedump_extra_class_table);
	opcodedump_compile_hook_seen = 0;
	opcodedump_compile_hook_matched = 0;
	opcodedump_compile_hook_captured = 0;
	opcodedump_execute_hook_seen = 0;
	opcodedump_execute_hook_matched = 0;
	opcodedump_execute_hook_captured = 0;
	opcodedump_internal_hook_seen = 0;
	opcodedump_internal_hook_matched = 0;
	opcodedump_internal_hook_captured = 0;
	opcodedump_internal_hook_last_filename[0] = '\0';
	opcodedump_internal_hook_last_function[0] = '\0';
	opcodedump_internal_hook_last_op_count = 0;
	opcodedump_execute_hook_last_filename[0] = '\0';
	opcodedump_execute_hook_last_function[0] = '\0';
	opcodedump_compile_hook_last_before[0] = '\0';
	opcodedump_compile_hook_last_after[0] = '\0';
	opcodedump_compile_hook_last_oa[0] = '\0';
	ic_efree_hook_calls = 0;
	ic_efree_canary_found = 0;
	ic_efree_step1_called = 0;
	ic_efree_replace_done = 0;
	ic_efree_extra_captured = 0;
	ic_efree_extra_functions = 0;
	ic_efree_desc4 = 0;
	ic_efree_desc7 = 0;
	memset(ic_efree_entry_words, 0, sizeof(ic_efree_entry_words));
	ic_efree_in_hook = 0;
	return SUCCESS;
}
/* }}} */

/* Remove if there's nothing to do at request end */
/* {{{ PHP_RSHUTDOWN_FUNCTION
 */
PHP_RSHUTDOWN_FUNCTION(opcodedump)
{
	opcodedump_reset_captured_op_array();
	if (Z_TYPE(opcodedump_extra_function_table) != IS_UNDEF) {
		zval_ptr_dtor(&opcodedump_extra_function_table);
		ZVAL_UNDEF(&opcodedump_extra_function_table);
	}
	if (Z_TYPE(opcodedump_extra_class_table) != IS_UNDEF) {
		zval_ptr_dtor(&opcodedump_extra_class_table);
		ZVAL_UNDEF(&opcodedump_extra_class_table);
	}
	return SUCCESS;
}
/* }}} */

/* {{{ PHP_MINFO_FUNCTION
 */
PHP_MINFO_FUNCTION(opcodedump)
{
	php_info_print_table_start();
	php_info_print_table_header(2, "opcodedump support", "enabled");
	php_info_print_table_end();

	/* Remove comments if you have entries in php.ini
	DISPLAY_INI_ENTRIES();
	*/
}
/* }}} */


/* {{{ opcodedump_functions[]
 *
 * Every user visible function must have an entry in opcodedump_functions[].
 */
const zend_function_entry opcodedump_functions[] = {
	PHP_FE(dasm_file,         arginfo_dasm_file)
	PHP_FE(dasm_string, 	arginfo_dasm_string)
	PHP_FE(dasm_current, 	arginfo_dasm_current)

	PHP_FE_END	/* Must be the last line in opcodedump_functions[] */
};
/* }}} */

/* {{{ opcodedump_module_entry
 */
zend_module_entry opcodedump_module_entry = {
	STANDARD_MODULE_HEADER,
	"opcodedump",
	opcodedump_functions,
	PHP_MINIT(opcodedump),
	PHP_MSHUTDOWN(opcodedump),
	PHP_RINIT(opcodedump),
	PHP_RSHUTDOWN(opcodedump),
	PHP_MINFO(opcodedump),
	PHP_OPCODEDUMP_VERSION,
	STANDARD_MODULE_PROPERTIES
};
/* }}} */

#ifdef COMPILE_DL_OPCODEDUMP
#ifdef ZTS
ZEND_TSRMLS_CACHE_DEFINE()
#endif
ZEND_GET_MODULE(opcodedump)
#endif

/*
 * Local variables:
 * tab-width: 4
 * c-basic-offset: 4
 * End:
 * vim600: noet sw=4 ts=4 fdm=marker
 * vim<600: noet sw=4 ts=4
 */
