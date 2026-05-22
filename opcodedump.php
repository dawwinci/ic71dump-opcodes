<?php

// Runtime IR dumps can include very large decoded literal tables. The default
// PHP CLI memory limit is too small and can leave a truncated JSON file.
if (function_exists('ini_set')) {
    @ini_set('memory_limit', '1024M');
}

if (!extension_loaded('opcodedump')) {
    fwrite(STDERR, "Extension 'opcodedump' is not loaded.\n");
    exit(1);
}

if (!function_exists('json_encode')) {
    define('JSON_PRETTY_PRINT',    128);
    define('JSON_UNESCAPED_SLASHES', 64);
    define('JSON_UNESCAPED_UNICODE', 256);
    function json_encode($value, $flags = 0, $depth = 512) {
        return _jenc($value, (bool)($flags & 128), 0);
    }
    function _jenc_str($s) {
        $r = '"';
        $n = strlen($s);
        for ($i = 0; $i < $n; $i++) {
            $c = $s[$i]; $o = ord($c);
            if      ($c === '"')  $r .= '\\"';
            elseif  ($c === '\\') $r .= '\\\\';
            elseif  ($c === "\n") $r .= '\\n';
            elseif  ($c === "\r") $r .= '\\r';
            elseif  ($c === "\t") $r .= '\\t';
            elseif  ($o < 0x20)  $r .= sprintf('\\u%04x', $o);
            else                  $r .= $c;
        }
        return $r . '"';
    }
    function _jenc($v, $p, $d) {
        if (is_null($v))   return 'null';
        if (is_bool($v))   return $v ? 'true' : 'false';
        if (is_int($v))    return (string)$v;
        if (is_float($v))  return (is_nan($v) || is_infinite($v)) ? 'null' : (string)$v;
        if (is_string($v)) return _jenc_str($v);
        if (!is_array($v)) return 'null';
        if (empty($v))     return '[]';
        $ks = array_keys($v);
        $il = ($ks === range(0, count($ks) - 1));
        $ind = $p ? str_repeat('    ', $d + 1) : '';
        $cl  = $p ? str_repeat('    ', $d)     : '';
        $nl  = $p ? "\n" : '';
        $com = $p ? ",\n" : ',';
        $sp  = $p ? ': '  : ':';
        $out = ($il ? '[' : '{') . $nl;
        $first = true;
        if ($il) {
            foreach ($v as $item) {
                if (!$first) $out .= $com;
                $out .= $ind . _jenc($item, $p, $d + 1);
                $first = false;
            }
        } else {
            foreach ($v as $k => $item) {
                if (!$first) $out .= $com;
                $out .= $ind . _jenc_str((string)$k) . $sp . _jenc($item, $p, $d + 1);
                $first = false;
            }
        }
        return $out . $nl . $cl . ($il ? ']' : '}');
    }
}

function normalize_key($key)
{
    static $aliases = array(
        'function_nam' => 'function_name',
        'function_tabl' => 'function_table',
        'class_tabl' => 'class_table',
        'arg_inf' => 'arg_info',
        'doc_commen' => 'doc_comment',
        'doc_comment_le' => 'doc_comment_len',
        'op_arra' => 'op_array',
        'typ' => 'type',
        'name_le' => 'name_len',
        'class_nam' => 'class_name',
        'class_name_le' => 'class_name_len',
        'default_static_members_tabl' => 'default_static_members_table',
        'default_properties_tabl'     => 'default_properties_table',
        'properties_inf' => 'properties_info',
        'offse' => 'offset',
        'flag' => 'flags',
        'nam'  => 'name',
        'default_valu'      => 'default_value',
        'has_default_valu'  => 'has_default_value',
        'op1.litera' => 'op1.literal',
        'op2.litera' => 'op2.literal',
        'result.litera' => 'result.literal',
        'handle' => 'handler',
        'opcode_inde' => 'opcode_index',
        'opcod' => 'opcode',
        'literal_inde' => 'literal_index',
        'parent_scop' => 'parent_scope',
        'closure_repor' => 'closure_report',
        'declared_lambda' => 'declared_lambdas',
        'dumped_closure_op_array' => 'dumped_closure_op_arrays',
        'missin' => 'missing',
        /* class constants / interfaces / traits (added in case 3) */
        'constants_tabl' => 'constants_table',
        'interface'      => 'interfaces',
        'trait'          => 'traits',
        'valu'           => 'value',
    );

    if (!is_string($key)) {
        return $key;
    }

    $key = str_replace("\0", '', $key);

    if (isset($aliases[$key])) {
        return $aliases[$key];
    }

    return $key;
}

function normalize_dump($value, $depth = 0)
{
    if (!is_array($value)) {
        return $value;
    }

    if ($depth > 16) {
        return '**depth_limit**';
    }

    $normalized = array();
    foreach ($value as $key => $item) {
        $key = normalize_key($key);
        $normalized[$key] = normalize_dump($item, $depth + 1);
    }

    return $normalized;
}

function normalize_literal_value($value, $depth = 0)
{
    if (!is_array($value)) {
        return normalize_dump($value, $depth);
    }

    $allScalar = true;
    $keys = array();
    $seen = 0;
    foreach ($value as $key => $item) {
        if ($seen < 20) {
            $keys[] = is_scalar($key) ? (string)$key : gettype($key);
        }
        $seen++;
        if (!(is_null($item) || is_bool($item) || is_int($item) || is_float($item) || is_string($item))) {
            $allScalar = false;
            break;
        }
    }

    if ($allScalar) {
        return normalize_dump($value, $depth);
    }

    return array(
        '__literal_array_skipped' => true,
        'count' => count($value),
        'keys' => $keys,
    );
}

function reorder_assoc(array $value, array $orderedKeys)
{
    $reordered = array();

    foreach ($orderedKeys as $key) {
        if (array_key_exists($key, $value)) {
            $reordered[$key] = $value[$key];
            unset($value[$key]);
        }
    }

    foreach ($value as $key => $item) {
        $reordered[$key] = $item;
    }

    return $reordered;
}

function normalize_opcode_entry(array $opcode)
{
    return reorder_assoc($opcode, array(
        'opcode',
        'op1_type',
        'op2_type',
        'result_type',
        'extended_value',
        'lineno',
        'opcode_name',
        'op1_type_name',
        'op2_type_name',
        'result_type_name',
        'op1.literal',
        'op2.literal',
        'result.literal',
        'op1.cv_name',
        'op2.cv_name',
        'result.cv_name',
        'result.constant',
        'result.var',
        'result.num',
        'result.opline_num',
        'op1.constant',
        'op1.var',
        'op1.num',
        'op1.opline_num',
        'op2.constant',
        'op2.var',
        'op2.num',
        'op2.opline_num',
        'handler',
    ));
}

function normalize_arg_info_entry(array $argInfo)
{
    return reorder_assoc($argInfo, array(
        'name',
        'name_len',
        'class_name',
        'class_name_len',
        'type',
        'type_hint',
        'allow_null',
        'pass_by_reference',
        'is_variadic',
    ));
}

function normalize_property_info_entry(array $propertyInfo)
{
    return reorder_assoc($propertyInfo, array(
        'name',
        'name_len',
        'doc_comment',
        'doc_comment_len',
        'offset',
        'flags',
        'ce',
    ));
}

function normalize_op_array_entry(array $opArray)
{
    if (isset($opArray['arg_info']) && is_array($opArray['arg_info'])) {
        foreach ($opArray['arg_info'] as $index => $argInfo) {
            if (is_array($argInfo)) {
                $opArray['arg_info'][$index] = normalize_arg_info_entry($argInfo);
            }
        }
    }

    if (isset($opArray['opcodes']) && is_array($opArray['opcodes'])) {
        foreach ($opArray['opcodes'] as $index => $opcode) {
            if (is_array($opcode)) {
                $opArray['opcodes'][$index] = normalize_opcode_entry($opcode);
            }
        }
    }

    return reorder_assoc($opArray, array(
        'type',
        'function_name',
        'fn_flags',
        'arg_info',
        'num_args',
        'required_num_args',
        'refcount',
        'literals',
        'last_literal',
        'opcodes',
        'last',
        'T',
        'live_range',
        'last_live_range',
        'try_catch_array',
        'last_try_catch',
        'static_variables',
        'closures',
        'closure_report',
        'filename',
        'doc_comment',
        'doc_comment_len',
        'line_start',
        'line_end',
        'early_binding',
        'cache_size',
        'vars',
        'last_var',
        'prototype',
        'scope',
    ));
}

function normalize_function_table(array $functionTable, $sourcePath)
{
    $normalized = array();
    $normalizedSource = normalize_path($sourcePath);

    foreach ($functionTable as $name => $entry) {
        if (!is_array($entry) || !isset($entry['op_array']) || !is_array($entry['op_array'])) {
            continue;
        }

        $opArray = $entry['op_array'];
        $entryPath = isset($opArray['filename']) ? normalize_path($opArray['filename']) : null;
        if ($entryPath !== $normalizedSource && $entryPath !== normalize_path('(ionCube-protected)')) {
            continue;
        }

        $entry['op_array'] = normalize_op_array_entry($opArray);
        $normalized[$name] = reorder_assoc($entry, array('op_array'));
    }

    return $normalized;
}

function normalize_class_table(array $classTable, $sourcePath)
{
    $normalized = array();

    foreach ($classTable as $name => $classInfo) {
        if (!is_array($classInfo)) {
            continue;
        }

        if (isset($classInfo['function_table']) && is_array($classInfo['function_table'])) {
            $classInfo['function_table'] = normalize_function_table($classInfo['function_table'], $sourcePath);
        }

        if (isset($classInfo['properties_info']) && is_array($classInfo['properties_info'])) {
            foreach ($classInfo['properties_info'] as $propName => $propInfo) {
                if (is_array($propInfo)) {
                    $classInfo['properties_info'][$propName] = normalize_property_info_entry($propInfo);
                }
            }
        }

        $normalized[$name] = reorder_assoc($classInfo, array(
            'type',
            'name',
            'name_len',
            'parent',
            'refcount',
            'ce_flags',
            'default_properties_count',
            'default_static_members_count',
            'default_properties_table',
            'default_static_members_table',
            'function_table',
            'properties_info',
            'constants_table',
            'interfaces',
            'traits',
        ));
    }

    return $normalized;
}

function prepare_dump_for_output(array $dump, $sourcePath)
{
    $prepared = $dump;

    $prepared['filename'] = basename($sourcePath);

    if (isset($prepared['op_array']) && is_array($prepared['op_array'])) {
        $prepared['op_array'] = normalize_op_array_entry($prepared['op_array']);
    }

    if (isset($prepared['function_table']) && is_array($prepared['function_table'])) {
        $prepared['function_table'] = normalize_function_table($prepared['function_table'], $sourcePath);
    }

    if (isset($prepared['class_table']) && is_array($prepared['class_table'])) {
        $prepared['class_table'] = normalize_class_table($prepared['class_table'], $sourcePath);
    }

    return reorder_assoc($prepared, array(
        'filename',
        'op_array',
        'function_table',
        'class_table',
    ));
}

function resolve_target($path, $scriptDir)
{
    $candidates = array(
        $path,
        $scriptDir . DIRECTORY_SEPARATOR . $path,
        getcwd() . DIRECTORY_SEPARATOR . $path,
    );

    foreach ($candidates as $candidate) {
        $real = realpath($candidate);
        if ($real !== false && is_file($real)) {
            return $real;
        }
    }

    return false;
}

function dump_output_path($path)
{
    return preg_replace('/\.php$/i', '', $path) . '.opcodes.txt';
}

function dump_json_output_path($path)
{
    return preg_replace('/\.php$/i', '', $path) . '.opcodes.json';
}

function opcode_label($opcode)
{
    if (isset($opcode['opcode_name']) && $opcode['opcode_name'] !== '') {
        return $opcode['opcode_name'];
    }

    return '#' . (isset($opcode['opcode']) ? $opcode['opcode'] : '?');
}

function normalize_path($path)
{
    if (!is_string($path)) {
        return null;
    }

    $path = str_replace('/', DIRECTORY_SEPARATOR, $path);

    return strtolower($path);
}

function describe_value($value)
{
    if (is_null($value)) {
        return null;
    }

    if (is_bool($value) || is_int($value) || is_float($value) || is_string($value)) {
        return $value;
    }

    if (is_array($value)) {
        $described = array();
        $count = 0;
        foreach ($value as $key => $item) {
            $described[$key] = describe_value($item);
            $count++;
            if ($count >= 20) {
                $described['...'] = 'truncated';
                break;
            }
        }
        return $described;
    }

    if (is_object($value)) {
        return 'object(' . get_class($value) . ')';
    }

    if (is_resource($value)) {
        return 'resource';
    }

    return (string) $value;
}

function is_printable_string($value)
{
    return is_string($value) && preg_match('/\A[\x09\x0A\x0D\x20-\x7E]*\z/', $value);
}

function safe_string($value, $previewLength = 160)
{
    $length = strlen($value);
    $preview = substr($value, 0, $previewLength);

    return array(
        'type' => 'string',
        'length' => $length,
        'printable' => is_printable_string($value),
        'value' => is_printable_string($value) ? $value : null,
        'preview' => is_printable_string($preview) ? $preview : null,
        'hex' => bin2hex($value),
        'base64' => base64_encode($value),
        'sha1' => sha1($value),
    );
}

function safe_value($value)
{
    if (is_string($value)) {
        return safe_string($value);
    }
    if (is_null($value)) {
        return array('type' => 'null', 'value' => null);
    }
    if (is_bool($value)) {
        return array('type' => 'bool', 'value' => $value);
    }
    if (is_int($value)) {
        return array('type' => 'int', 'value' => $value);
    }
    if (is_float($value)) {
        return array('type' => 'float', 'value' => $value);
    }
    if (is_array($value)) {
        $items = array();
        foreach ($value as $key => $item) {
            $items[$key] = safe_value($item);
        }
        return array('type' => 'array', 'value' => $items);
    }

    return array('type' => gettype($value), 'value' => (string)$value);
}

function literal_ir($literal, $index)
{
    $safe = safe_value($literal);
    $safe['index'] = $index;
    return reorder_assoc($safe, array(
        'index',
        'type',
        'length',
        'printable',
        'value',
        'preview',
        'hex',
        'base64',
        'sha1',
    ));
}

function operand_ir(array $opcode, $prefix)
{
    $typeKey = $prefix . '_type';
    $typeNameKey = $prefix . '_type_name';
    $literalKey = $prefix . '.literal';
    $cvNameKey = $prefix . '.cv_name';
    $constantKey = $prefix . '.constant';
    $varKey = $prefix . '.var';
    $numKey = $prefix . '.num';
    $oplineKey = $prefix . '.opline_num';

    $operand = array(
        'type' => isset($opcode[$typeKey]) ? $opcode[$typeKey] : null,
        'type_name' => isset($opcode[$typeNameKey]) ? $opcode[$typeNameKey] : null,
        'constant' => isset($opcode[$constantKey]) ? $opcode[$constantKey] : null,
        'var' => isset($opcode[$varKey]) ? $opcode[$varKey] : null,
        'num' => isset($opcode[$numKey]) ? $opcode[$numKey] : null,
        'opline_num' => isset($opcode[$oplineKey]) ? $opcode[$oplineKey] : null,
        'cv_name' => isset($opcode[$cvNameKey]) ? $opcode[$cvNameKey] : null,
    );

    if (array_key_exists($literalKey, $opcode)) {
        $operand['literal'] = safe_value($opcode[$literalKey]);
    }

    foreach (array(
        'jump_target',
        'jump_target_raw',
        'jump_target_line_gap',
        'jump_target_source',
        'raw_u32',
        'ioncube_has_desc',
        'ioncube_flag',
        'ioncube_key_byte',
        'ioncube_key_dword',
    ) as $suffix) {
        $key = $prefix . '.' . $suffix;
        if (array_key_exists($key, $opcode)) {
            $operand[$suffix] = $opcode[$key];
        }
    }

    return $operand;
}

function opcode_operand_target(array $opcode, $prefix)
{
    $preferred = $prefix . '.jump_target';
    $fallback = $prefix . '.opline_num';
    if (isset($opcode[$preferred]) && (int)$opcode[$preferred] >= 0) {
        return (int)$opcode[$preferred];
    }
    if (isset($opcode[$fallback])) {
        return (int)$opcode[$fallback];
    }
    return null;
}

function opcode_operand_raw_target(array $opcode, $prefix)
{
    $raw = $prefix . '.jump_target_raw';
    $fallback = $prefix . '.opline_num';
    if (isset($opcode[$raw]) && (int)$opcode[$raw] >= 0) {
        return (int)$opcode[$raw];
    }
    if (isset($opcode[$fallback])) {
        return (int)$opcode[$fallback];
    }
    return null;
}

function opcode_jump_targets(array $opcode, $index = null)
{
    $name = isset($opcode['opcode_name']) ? $opcode['opcode_name'] : '';
    $targets = array();

    $op1Target = array('ZEND_JMP', 'ZEND_FAST_CALL');
    $op2Target = array(
        'ZEND_JMPZ',
        'ZEND_JMPNZ',
        'ZEND_JMPZNZ',
        'ZEND_JMPZ_EX',
        'ZEND_JMPNZ_EX',
        'ZEND_FE_RESET_R',
        'ZEND_FE_RESET_RW',
        'ZEND_JMP_SET',
        'ZEND_COALESCE',
        'ZEND_ASSERT_CHECK',
        'ZEND_CATCH',
    );

    if (in_array($name, $op1Target, true)) {
        $target = opcode_operand_target($opcode, 'op1');
        if ($target !== null) {
            $targets[] = $target;
        }
    }
    if (in_array($name, $op2Target, true)) {
        $target = opcode_operand_target($opcode, 'op2');
        if ($target !== null) {
            $targets[] = $target;
        }
    }
    // JMPZNZ second target: non-zero/non-null branch resolved by C extension
    if ($name === 'ZEND_JMPZNZ' && isset($opcode['jmpznz_true_opline']) && (int)$opcode['jmpznz_true_opline'] >= 0) {
        $targets[] = (int)$opcode['jmpznz_true_opline'];
    }
    if (($name === 'ZEND_FE_FETCH_R' || $name === 'ZEND_FE_FETCH_RW') &&
        $index !== null && isset($opcode['extended_value'])) {
        // PHP 7.1 x86 stores FE_FETCH's exit jump in extended_value as a
        // byte distance from the current opline. zend_op is 28 bytes here.
        $distance = (int)$opcode['extended_value'];
        if ($distance > 0 && ($distance % 28) === 0) {
            $targets[] = (int)$index + (int)($distance / 28);
        }
    }

    return array_values(array_unique(array_filter($targets, function ($target) {
        return $target >= 0;
    })));
}

function opcode_jump_targets_raw(array $opcode, $index = null)
{
    $name = isset($opcode['opcode_name']) ? $opcode['opcode_name'] : '';
    $targets = array();

    if (in_array($name, array('ZEND_JMP', 'ZEND_FAST_CALL'), true)) {
        $target = opcode_operand_raw_target($opcode, 'op1');
        if ($target !== null) {
            $targets[] = $target;
        }
    }
    if (in_array($name, array(
        'ZEND_JMPZ',
        'ZEND_JMPNZ',
        'ZEND_JMPZNZ',
        'ZEND_JMPZ_EX',
        'ZEND_JMPNZ_EX',
        'ZEND_FE_RESET_R',
        'ZEND_FE_RESET_RW',
        'ZEND_JMP_SET',
        'ZEND_COALESCE',
        'ZEND_ASSERT_CHECK',
        'ZEND_CATCH',
    ), true)) {
        $target = opcode_operand_raw_target($opcode, 'op2');
        if ($target !== null) {
            $targets[] = $target;
        }
    }
    if ($name === 'ZEND_JMPZNZ' && isset($opcode['jmpznz_true_opline']) && (int)$opcode['jmpznz_true_opline'] >= 0) {
        $targets[] = (int)$opcode['jmpznz_true_opline'];
    }
    if (($name === 'ZEND_FE_FETCH_R' || $name === 'ZEND_FE_FETCH_RW') &&
        $index !== null && isset($opcode['extended_value'])) {
        $distance = (int)$opcode['extended_value'];
        if ($distance > 0 && ($distance % 28) === 0) {
            $targets[] = (int)$index + (int)($distance / 28);
        }
    }

    return array_values(array_unique(array_filter($targets, function ($target) {
        return $target >= 0;
    })));
}

// PHP 7.2 extended_value semantics per opcode (zend_compile.h)
function decode_extended_value($opcodeName, $extVal)
{
    if ($extVal === null) {
        return null;
    }

    switch ($opcodeName) {
        case 'ZEND_INCLUDE_OR_EVAL':
            // ZEND_EVAL=1 ZEND_INCLUDE=2 ZEND_INCLUDE_ONCE=4 ZEND_REQUIRE=8 ZEND_REQUIRE_ONCE=16
            $map = array(1 => 'eval', 2 => 'include', 4 => 'include_once', 8 => 'require', 16 => 'require_once');
            return isset($map[$extVal]) ? $map[$extVal] : 'unknown(' . $extVal . ')';

        case 'ZEND_CAST':
            // IS_NULL=1 IS_LONG=4 IS_DOUBLE=5 IS_STRING=6 IS_ARRAY=7 IS_OBJECT=8 _IS_BOOL=13
            $map = array(1 => 'null', 2 => 'false', 3 => 'bool', 4 => 'int', 5 => 'float',
                         6 => 'string', 7 => 'array', 8 => 'object', 13 => 'bool');
            return isset($map[$extVal]) ? $map[$extVal] : 'unknown(' . $extVal . ')';

        case 'ZEND_CATCH':
            // PHP 7.2: extended_value != 0 means this is the last catch in the chain
            return array('is_last_catch' => (bool)$extVal);

        case 'ZEND_FETCH_R':
        case 'ZEND_FETCH_W':
        case 'ZEND_FETCH_RW':
        case 'ZEND_FETCH_FUNC_ARG':
        case 'ZEND_FETCH_UNSET':
        case 'ZEND_FETCH_IS':
            // ZEND_FETCH_TYPE_MASK=0x70000000 ZEND_FETCH_GLOBAL=0 ZEND_FETCH_LOCAL=0x10000000
            $type = $extVal & 0x70000000;
            $typeMap = array(0 => 'global', 0x10000000 => 'local', 0x40000000 => 'global_lock');
            return array(
                'fetch_type' => isset($typeMap[$type]) ? $typeMap[$type] : 'unknown(0x' . dechex($type) . ')',
                'arg'        => $extVal & 0x000fffff,
            );

        default:
            return null;
    }
}

function opcode_ir(array $opcode, $index)
{
    $targets    = opcode_jump_targets($opcode, $index);
    $opcodeName = opcode_label($opcode);
    $extVal     = isset($opcode['extended_value']) ? $opcode['extended_value'] : null;

    // Mask ionCube-injected bits from lineno (same mask used for line_start/line_end in C ext)
    $linenoRaw = isset($opcode['lineno']) ? (int)$opcode['lineno'] : null;
    $lineno    = $linenoRaw !== null ? ($linenoRaw & ~0x600000) : null;

    $ir = array(
        'index'                  => $index,
        'line'                   => $lineno,
        'lineno_raw'             => $linenoRaw !== $lineno ? $linenoRaw : null,
        'opcode'                 => isset($opcode['opcode']) ? $opcode['opcode'] : null,
        'opcode_name'            => $opcodeName,
        'extended_value'         => $extVal,
        'extended_value_decoded' => decode_extended_value($opcodeName, $extVal),
        'op1'                    => operand_ir($opcode, 'op1'),
        'op2'                    => operand_ir($opcode, 'op2'),
        'result'                 => operand_ir($opcode, 'result'),
        'jump_targets_raw'       => opcode_jump_targets_raw($opcode, $index),
        'jump_targets'           => $targets,
        'is_call'                => in_array($opcodeName, array('ZEND_INIT_FCALL', 'ZEND_INIT_FCALL_BY_NAME', 'ZEND_INIT_METHOD_CALL', 'ZEND_INIT_STATIC_METHOD_CALL', 'ZEND_DO_FCALL', 'ZEND_DO_FCALL_BY_NAME'), true),
        'is_include_or_eval'     => $opcodeName === 'ZEND_INCLUDE_OR_EVAL',
        'is_lambda_declare'      => $opcodeName === 'ZEND_DECLARE_LAMBDA_FUNCTION',
    );

    // JMPZNZ second target from C extension (non-zero/non-null branch)
    if ($opcodeName === 'ZEND_JMPZNZ' && isset($opcode['jmpznz_true_opline'])) {
        $ir['jmpznz_true_opline'] = (int)$opcode['jmpznz_true_opline'];
    }

    // Propagate decode_failed flag set by C extension on unreadable opcodes
    if (!empty($opcode['decode_failed'])) {
        $ir['decode_failed'] = true;
    }

    return $ir;
}

function opcode_falls_through($opcodeName)
{
    return !in_array($opcodeName, array(
        'ZEND_JMP',
        'ZEND_RETURN',
        'ZEND_RETURN_BY_REF',
        'ZEND_GENERATOR_RETURN',
        'ZEND_FAST_RET',
        'ZEND_THROW',
        'ZEND_EXIT',
    ), true);
}

function build_cfg(array $opcodes)
{
    $count = count($opcodes);
    if ($count === 0) {
        return array('blocks' => array(), 'edges' => array());
    }

    $leaders = array(0 => true);
    foreach ($opcodes as $index => $opcode) {
        foreach (opcode_jump_targets($opcode, $index) as $target) {
            if ($target >= 0 && $target < $count) {
                $leaders[$target] = true;
            }
        }
        if (!empty(opcode_jump_targets($opcode, $index)) && $index + 1 < $count) {
            $leaders[$index + 1] = true;
        }
    }

    $leaderList = array_keys($leaders);
    sort($leaderList, SORT_NUMERIC);

    $blocks = array();
    $opToBlock = array();
    foreach ($leaderList as $blockIndex => $start) {
        $end = ($blockIndex + 1 < count($leaderList)) ? $leaderList[$blockIndex + 1] - 1 : $count - 1;
        $id = 'B' . $blockIndex;
        $blocks[] = array(
            'id' => $id,
            'start' => $start,
            'end' => $end,
        );
        for ($i = $start; $i <= $end; $i++) {
            $opToBlock[$i] = $id;
        }
    }

    $edges = array();
    foreach ($blocks as $block) {
        $lastIndex = $block['end'];
        $lastOpcode = isset($opcodes[$lastIndex]) && is_array($opcodes[$lastIndex]) ? $opcodes[$lastIndex] : array();
        $lastName = opcode_label($lastOpcode);

        foreach (opcode_jump_targets($lastOpcode, $lastIndex) as $target) {
            if (isset($opToBlock[$target])) {
                $edges[] = array('from' => $block['id'], 'to' => $opToBlock[$target], 'kind' => 'jump');
            }
        }

        if (opcode_falls_through($lastName) && $lastIndex + 1 < $count && isset($opToBlock[$lastIndex + 1])) {
            $edges[] = array('from' => $block['id'], 'to' => $opToBlock[$lastIndex + 1], 'kind' => 'fallthrough');
        }
    }

    return array('blocks' => $blocks, 'edges' => $edges);
}

function build_opcode_stats(array $opcodes)
{
    $stats = array();
    foreach ($opcodes as $opcode) {
        if (!is_array($opcode)) {
            continue;
        }
        $label = opcode_label($opcode);
        if (!isset($stats[$label])) {
            $stats[$label] = 0;
        }
        $stats[$label]++;
    }
    ksort($stats);
    return $stats;
}

function build_literal_xrefs(array $opcodes)
{
    $xrefs = array();
    foreach ($opcodes as $index => $opcode) {
        if (!is_array($opcode)) {
            continue;
        }
        foreach (array('op1', 'op2', 'result') as $operand) {
            $key = $operand . '.constant';
            if (!isset($opcode[$key]) || !isset($opcode[$operand . '.literal'])) {
                continue;
            }
            $literalIndex = (int)$opcode[$key];
            if (!isset($xrefs[$literalIndex])) {
                $xrefs[$literalIndex] = array();
            }
            $xrefs[$literalIndex][] = array(
                'opcode_index' => $index,
                'opcode_name' => opcode_label($opcode),
                'operand' => $operand,
            );
        }
    }
    ksort($xrefs);
    return $xrefs;
}

function build_decompile_sites(array $opcodes)
{
    $sites = array(
        'calls' => array(),
        'include_eval' => array(),
        'lambda_declarations' => array(),
        'assignments' => array(),
        'returns' => array(),
    );

    foreach ($opcodes as $index => $opcode) {
        if (!is_array($opcode)) {
            continue;
        }
        $label = opcode_label($opcode);
        $entry = array(
            'opcode_index' => $index,
            'opcode_name' => $label,
            'line' => isset($opcode['lineno']) ? $opcode['lineno'] : null,
        );

        if (in_array($label, array('ZEND_INIT_FCALL', 'ZEND_INIT_FCALL_BY_NAME', 'ZEND_INIT_METHOD_CALL', 'ZEND_INIT_STATIC_METHOD_CALL', 'ZEND_DO_FCALL', 'ZEND_DO_FCALL_BY_NAME'), true)) {
            $entry['op1'] = operand_ir($opcode, 'op1');
            $entry['op2'] = operand_ir($opcode, 'op2');
            $sites['calls'][] = $entry;
        } elseif ($label === 'ZEND_INCLUDE_OR_EVAL') {
            $entry['op1'] = operand_ir($opcode, 'op1');
            $entry['extended_value'] = isset($opcode['extended_value']) ? $opcode['extended_value'] : null;
            $sites['include_eval'][] = $entry;
        } elseif ($label === 'ZEND_DECLARE_LAMBDA_FUNCTION') {
            $entry['op1'] = operand_ir($opcode, 'op1');
            $entry['result'] = operand_ir($opcode, 'result');
            $sites['lambda_declarations'][] = $entry;
        } elseif (strpos($label, 'ZEND_ASSIGN') === 0) {
            $entry['op1'] = operand_ir($opcode, 'op1');
            $entry['op2'] = operand_ir($opcode, 'op2');
            $entry['result'] = operand_ir($opcode, 'result');
            $sites['assignments'][] = $entry;
        } elseif ($label === 'ZEND_RETURN') {
            $entry['op1'] = operand_ir($opcode, 'op1');
            $sites['returns'][] = $entry;
        }
    }

    return $sites;
}

// PHP 7.2 fn_flags bitmask — zend_compile.h
// ZEND_ACC_STATIC=0x01 ABSTRACT=0x02 FINAL=0x04 PUBLIC=0x100 PROTECTED=0x200 PRIVATE=0x400
// ZEND_ACC_VARIADIC=0x1000000 RETURN_REFERENCE=0x4000000 HAS_RETURN_TYPE=0x40000000
function decode_fn_flags($flags)
{
    $flags = (int)$flags;
    $vis = 'none';
    if ($flags & 0x100)      $vis = 'public';
    elseif ($flags & 0x200)  $vis = 'protected';
    elseif ($flags & 0x400)  $vis = 'private';

    return array(
        'visibility'        => $vis,
        'is_static'         => (bool)($flags & 0x01),
        'is_abstract'       => (bool)($flags & 0x02),
        'is_final'          => (bool)($flags & 0x04),
        'is_ctor'           => (bool)($flags & 0x2000),
        'is_dtor'           => (bool)($flags & 0x4000),
        'is_deprecated'     => (bool)($flags & 0x40000),
        'is_closure'        => (bool)($flags & 0x100000),
        'is_generator'      => (bool)($flags & 0x800000),
        'is_variadic'       => (bool)($flags & 0x1000000),
        'returns_reference' => (bool)($flags & 0x4000000),
        'has_return_type'   => (bool)($flags & 0x40000000),
    );
}

// PHP 7.2 ce_flags bitmask — zend_compile.h
// ZEND_ACC_FINAL=0x04 IMPLICIT_ABSTRACT=0x10 EXPLICIT_ABSTRACT=0x20
// ZEND_ACC_INTERFACE=0x40 ZEND_ACC_TRAIT=0x80 ZEND_ACC_ANON_CLASS=0x100
function decode_ce_flags($flags)
{
    $flags = (int)$flags;
    return array(
        'is_interface'         => (bool)($flags & 0x40),
        'is_trait'             => (bool)($flags & 0x80),
        'is_abstract'          => (bool)(($flags & 0x10) || ($flags & 0x20)),
        'is_explicit_abstract' => (bool)($flags & 0x20),
        'is_final'             => (bool)($flags & 0x04),
        'is_anon'              => (bool)($flags & 0x100),
    );
}

// PHP 7.2 property flags — same visibility bits as fn_flags, plus ZEND_ACC_STATIC=0x01
function decode_property_flags($flags)
{
    $flags = (int)$flags;
    $vis = 'public';
    if ($flags & 0x100)      $vis = 'public';
    elseif ($flags & 0x200)  $vis = 'protected';
    elseif ($flags & 0x400)  $vis = 'private';

    return array(
        'visibility' => $vis,
        'is_static'  => (bool)($flags & 0x01),
    );
}

function arg_info_ir($argInfoArray, $numArgs, $requiredNumArgs)
{
    if (!is_array($argInfoArray) || empty($argInfoArray)) {
        return array();
    }

    // PHP 7.2 type codes from zend_types.h
    $typeCodes = array(
        1 => 'null', 2 => 'false', 3 => 'bool', 4 => 'int',
        5 => 'float', 6 => 'string', 7 => 'array', 8 => 'object', 13 => 'bool',
    );

    $result = array();
    foreach ($argInfoArray as $index => $argInfo) {
        if (!is_array($argInfo)) {
            continue;
        }

        $name      = isset($argInfo['name']) && is_string($argInfo['name']) ? $argInfo['name'] : null;
        $className = isset($argInfo['class_name']) && is_string($argInfo['class_name']) && $argInfo['class_name'] !== ''
            ? $argInfo['class_name'] : null;
        $typeCode  = isset($argInfo['type']) ? (int)$argInfo['type'] : 0;
        $typeName  = $className !== null
            ? $className
            : (isset($typeCodes[$typeCode]) ? $typeCodes[$typeCode] : ($typeCode > 0 ? 'type(' . $typeCode . ')' : null));

        $hasDefault = $numArgs !== null && $requiredNumArgs !== null
            ? ((int)$index >= (int)$requiredNumArgs)
            : null;

        $result[] = array(
            'index'             => (int)$index,
            'name'              => $name,
            'type_name'         => $typeName,
            'class_name'        => $className,
            'type_code'         => $typeCode,
            'pass_by_reference' => isset($argInfo['pass_by_reference']) ? (bool)$argInfo['pass_by_reference'] : false,
            'allow_null'        => isset($argInfo['allow_null'])        ? (bool)$argInfo['allow_null']        : false,
            'is_variadic'       => isset($argInfo['is_variadic'])       ? (bool)$argInfo['is_variadic']       : false,
            'has_default'       => $hasDefault,
        );
    }
    return $result;
}

// Decode return type from arg_info[-1] (extracted by C extension as return_type_info)
function return_type_ir($rawReturnType)
{
    if (!is_array($rawReturnType)) {
        return null;
    }

    $typeCodes = array(
        1 => 'null', 2 => 'false', 3 => 'bool', 4 => 'int',
        5 => 'float', 6 => 'string', 7 => 'array', 8 => 'object', 13 => 'bool',
    );

    $className = isset($rawReturnType['class_name']) && is_string($rawReturnType['class_name']) && $rawReturnType['class_name'] !== ''
        ? $rawReturnType['class_name'] : null;
    $typeCode  = isset($rawReturnType['type']) ? (int)$rawReturnType['type'] : 0;
    $typeName  = $className !== null
        ? $className
        : (isset($typeCodes[$typeCode]) ? $typeCodes[$typeCode] : ($typeCode > 0 ? 'type(' . $typeCode . ')' : null));

    return array(
        'type_name'  => $typeName,
        'class_name' => $className,
        'type_code'  => $typeCode,
        'allow_null' => isset($rawReturnType['allow_null']) ? (bool)$rawReturnType['allow_null'] : false,
    );
}

function live_range_ir($liveRangeArray)
{
    $result = array();
    foreach ($liveRangeArray as $entry) {
        if (!is_array($entry)) {
            continue;
        }
        $result[] = array(
            'var'   => isset($entry['var'])   ? $entry['var']   : null,
            'start' => isset($entry['start']) ? $entry['start'] : null,
            'end'   => isset($entry['end'])   ? $entry['end']   : null,
        );
    }
    return $result;
}

function try_catch_ir(array $tryCatchArray)
{
    $result = array();
    foreach ($tryCatchArray as $entry) {
        if (!is_array($entry)) {
            continue;
        }
        $result[] = array(
            'try_op'     => isset($entry['try_op'])     ? $entry['try_op']     : null,
            'catch_op'   => isset($entry['catch_op'])   ? $entry['catch_op']   : null,
            'finally_op' => isset($entry['finally_op']) ? $entry['finally_op'] : null,
            'finally_end'=> isset($entry['finally_end'])? $entry['finally_end']: null,
        );
    }
    return $result;
}

function op_array_ir($id, $kind, array $opArray, array $meta = array())
{
    $literals = isset($opArray['literals']) && is_array($opArray['literals']) ? $opArray['literals'] : array();
    $opcodes  = isset($opArray['opcodes'])  && is_array($opArray['opcodes'])  ? $opArray['opcodes']  : array();
    $literalIr = array();
    $opcodeIr  = array();

    foreach ($literals as $index => $literal) {
        $literalIr[] = literal_ir($literal, $index);
    }
    foreach ($opcodes as $index => $opcode) {
        if (is_array($opcode)) {
            $opcodeIr[] = opcode_ir($opcode, $index);
        }
    }

    $tryCatch  = isset($opArray['try_catch_array']) && is_array($opArray['try_catch_array'])
        ? try_catch_ir($opArray['try_catch_array']) : array();
    $liveRange = isset($opArray['live_range']) && is_array($opArray['live_range'])
        ? live_range_ir($opArray['live_range']) : array();

    $fnFlags         = isset($opArray['fn_flags'])         ? (int)$opArray['fn_flags']         : null;
    $numArgs         = isset($opArray['num_args'])         ? (int)$opArray['num_args']         : null;
    $requiredNumArgs = isset($opArray['required_num_args'])? (int)$opArray['required_num_args'] : null;
    $rawArgInfo      = isset($opArray['arg_info']) && is_array($opArray['arg_info']) ? $opArray['arg_info'] : null;
    $rawReturnType   = isset($opArray['return_type_info']) && is_array($opArray['return_type_info']) ? $opArray['return_type_info'] : null;

    return array(
        'id'                 => $id,
        'kind'               => $kind,
        'meta'               => $meta,
        'function_name'      => isset($opArray['function_name']) ? safe_value($opArray['function_name']) : safe_value(null),
        'filename'           => isset($opArray['filename'])      ? safe_value($opArray['filename'])      : safe_value(null),
        'scope'              => isset($opArray['scope'])         ? safe_value($opArray['scope'])         : safe_value(null),
        'line_start'         => isset($opArray['line_start'])    ? $opArray['line_start']                : null,
        'line_end'           => isset($opArray['line_end'])      ? $opArray['line_end']                  : null,
        'fn_flags'           => $fnFlags,
        'fn_flags_decoded'   => $fnFlags !== null ? decode_fn_flags($fnFlags) : null,
        'num_args'           => $numArgs,
        'required_num_args'  => $requiredNumArgs,
        'arg_info'           => arg_info_ir($rawArgInfo, $numArgs, $requiredNumArgs),
        'return_type_info'   => return_type_ir($rawReturnType),
        'doc_comment'        => isset($opArray['doc_comment']) ? safe_value($opArray['doc_comment']) : safe_value(null),
        'vars'               => isset($opArray['vars'])        ? safe_value($opArray['vars'])        : safe_value(null),
        'last_var'           => isset($opArray['last_var'])    ? $opArray['last_var']                : null,
        'T'                  => isset($opArray['T'])           ? $opArray['T']                       : null,
        'static_variables'   => isset($opArray['static_variables']) && is_array($opArray['static_variables'])
            ? safe_value($opArray['static_variables']) : safe_value(null),
        'try_catch'          => $tryCatch,
        'live_range'         => $liveRange,
        'literals'           => $literalIr,
        'opcodes'            => $opcodeIr,
        'cfg'                => build_cfg($opcodes),
        'analysis'           => array(
            'opcode_stats'   => build_opcode_stats($opcodes),
            'literal_xrefs'  => build_literal_xrefs($opcodes),
            'sites'          => build_decompile_sites($opcodes),
        ),
        'closure_report'     => isset($opArray['closure_report']) ? $opArray['closure_report'] : array(),
    );
}

function add_ir_op_array(array &$ir, $id, $kind, array $opArray, array $meta = array())
{
    if (isset($ir['op_arrays'][$id])) {
        return;
    }

    $ir['op_arrays'][$id] = op_array_ir($id, $kind, $opArray, $meta);
}

function build_decompile_ir($sourcePath, array $dump)
{
    $ir = array(
        'format' => 'ic71dump-ir-v1',
        'source_file' => $sourcePath,
        'summary' => array(
            'op_array_count' => 0,
            'function_count' => 0,
            'closure_count' => 0,
            'class_count' => isset($dump['class_table']) && is_array($dump['class_table']) ? count($dump['class_table']) : 0,
        ),
        'entry' => 'main',
        'op_arrays' => array(),
        'function_index' => array(),
        'closure_index' => array(),
        'class_index' => array(),
    );

    if (isset($dump['op_array']) && is_array($dump['op_array'])) {
        add_ir_op_array($ir, 'main', 'main', $dump['op_array']);

        if (isset($dump['op_array']['closures']) && is_array($dump['op_array']['closures'])) {
            foreach ($dump['op_array']['closures'] as $closure) {
                if (!is_array($closure) || !isset($closure['op_array']) || !is_array($closure['op_array'])) {
                    continue;
                }
                $lambdaHex = isset($closure['lambda_id_hex']) ? $closure['lambda_id_hex'] : sha1(serialize($closure));
                $id = 'closure:' . $lambdaHex;
                add_ir_op_array($ir, $id, 'closure', $closure['op_array'], array(
                    'lambda_id' => isset($closure['lambda_id']) ? safe_value($closure['lambda_id']) : safe_value(null),
                    'lambda_id_hex' => $lambdaHex,
                    'literal_index' => isset($closure['literal_index']) ? $closure['literal_index'] : null,
                    'opcode_index' => isset($closure['opcode_index']) ? $closure['opcode_index'] : null,
                    'parent' => 'main',
                ));
                $ir['closure_index'][$lambdaHex] = $id;
            }
        }
    }

    if (isset($dump['function_table']) && is_array($dump['function_table'])) {
        foreach ($dump['function_table'] as $name => $entry) {
            if (!is_array($entry) || !isset($entry['op_array']) || !is_array($entry['op_array'])) {
                continue;
            }
            $keyHex = isset($entry['function_table_key_hex']) ? $entry['function_table_key_hex'] : bin2hex((string)$name);
            $isClosure = isset($entry['function_table_key']) && is_string($entry['function_table_key']) && strpos($entry['function_table_key'], '{closure}') !== false;
            $id = ($isClosure ? 'closure:' : 'function:') . $keyHex;
            add_ir_op_array($ir, $id, $isClosure ? 'closure' : 'function', $entry['op_array'], array(
                'function_table_key' => isset($entry['function_table_key']) ? safe_value($entry['function_table_key']) : safe_value($name),
                'function_table_key_hex' => $keyHex,
            ));
            if ($isClosure) {
                $ir['closure_index'][$keyHex] = $id;
            } else {
                $ir['function_index'][$keyHex] = $id;
            }
        }
    }

    if (isset($dump['class_table']) && is_array($dump['class_table'])) {
        foreach ($dump['class_table'] as $className => $classInfo) {
            $classId  = 'class:' . bin2hex((string)$className);
            $ceFlags  = isset($classInfo['ce_flags']) ? (int)$classInfo['ce_flags'] : null;

            // Build properties_info with flags_decoded + default_value (now from C extension directly)
            $propertiesInfo = array();
            if (isset($classInfo['properties_info']) && is_array($classInfo['properties_info'])) {
                foreach ($classInfo['properties_info'] as $propName => $propInfo) {
                    if (!is_array($propInfo)) {
                        $propertiesInfo[(string)$propName] = safe_value($propInfo);
                        continue;
                    }
                    $propFlags = isset($propInfo['flags']) ? (int)$propInfo['flags'] : null;
                    $propertiesInfo[(string)$propName] = array(
                        'name'              => isset($propInfo['name'])            ? safe_value($propInfo['name'])            : safe_value(null),
                        'flags'             => $propFlags,
                        'flags_decoded'     => $propFlags !== null ? decode_property_flags($propFlags) : null,
                        'offset'            => isset($propInfo['offset'])          ? $propInfo['offset']                      : null,
                        'doc_comment'       => isset($propInfo['doc_comment'])     ? safe_value($propInfo['doc_comment'])     : safe_value(null),
                        'class_name'        => isset($propInfo['class_name'])      ? safe_value($propInfo['class_name'])      : safe_value(null),
                        // default_value now comes directly from C (fixed bug where prop was computed but unused)
                        'has_default_value' => !empty($propInfo['has_default_value']),
                        'default_value'     => array_key_exists('default_value', $propInfo)
                            ? safe_value($propInfo['default_value']) : null,
                    );
                }
            }

            // Build properties_merged: join properties_info + default values from the right table.
            // Instance props are indexed positionally in default_properties_table sorted by offset.
            // Static props use offset as direct index into default_static_members_table.
            $propertiesMerged = array();
            $defaultInstTable  = isset($classInfo['default_properties_table'])     && is_array($classInfo['default_properties_table'])     ? $classInfo['default_properties_table']     : array();
            $defaultStatTable  = isset($classInfo['default_static_members_table']) && is_array($classInfo['default_static_members_table']) ? $classInfo['default_static_members_table'] : array();

            // Separate instance/static, sort instance by offset to get positional index
            $instanceProps = array();
            $staticProps   = array();
            foreach ($propertiesInfo as $propName => $propData) {
                $isStatic = isset($propData['flags_decoded']) && !empty($propData['flags_decoded']['is_static']);
                if ($isStatic) {
                    $staticProps[$propName] = $propData;
                } else {
                    $instanceProps[$propName] = $propData;
                }
            }
            uasort($instanceProps, function ($a, $b) {
                $oa = isset($a['offset']) ? (int)$a['offset'] : 0;
                $ob = isset($b['offset']) ? (int)$b['offset'] : 0;
                return $oa - $ob;
            });

            $instIdx = 0;
            foreach ($instanceProps as $propName => $propData) {
                $defaultVal = array_key_exists($instIdx, $defaultInstTable)
                    ? safe_value($defaultInstTable[$instIdx]) : null;
                $propertiesMerged[$propName] = array(
                    'name'          => $propName,
                    'flags'         => $propData['flags'],
                    'flags_decoded' => $propData['flags_decoded'],
                    'default_value' => $defaultVal,
                    'is_static'     => false,
                    'doc_comment'   => isset($propData['doc_comment']) ? $propData['doc_comment'] : null,
                );
                $instIdx++;
            }
            foreach ($staticProps as $propName => $propData) {
                $offset     = isset($propData['offset']) ? (int)$propData['offset'] : -1;
                $defaultVal = ($offset >= 0 && array_key_exists($offset, $defaultStatTable))
                    ? safe_value($defaultStatTable[$offset]) : null;
                $propertiesMerged[$propName] = array(
                    'name'          => $propName,
                    'flags'         => $propData['flags'],
                    'flags_decoded' => $propData['flags_decoded'],
                    'default_value' => $defaultVal,
                    'is_static'     => true,
                    'doc_comment'   => isset($propData['doc_comment']) ? $propData['doc_comment'] : null,
                );
            }

            // Build constants_table with safe_value per constant value
            $constantsTable = array();
            if (isset($classInfo['constants_table']) && is_array($classInfo['constants_table'])) {
                foreach ($classInfo['constants_table'] as $constName => $constInfo) {
                    if (!is_array($constInfo)) {
                        $constantsTable[(string)$constName] = safe_value($constInfo);
                        continue;
                    }
                    $constantsTable[(string)$constName] = array(
                        'value'       => array_key_exists('value', $constInfo) ? safe_value($constInfo['value']) : null,
                        'doc_comment' => isset($constInfo['doc_comment']) ? safe_value($constInfo['doc_comment']) : safe_value(null),
                        'ce'          => isset($constInfo['ce'])          ? safe_value($constInfo['ce'])          : safe_value(null),
                    );
                }
            }

            $ir['class_index'][$classId] = array(
                'name'                         => safe_value($className),
                'ce_flags'                     => $ceFlags,
                'ce_flags_decoded'             => $ceFlags !== null ? decode_ce_flags($ceFlags) : null,
                'parent'                       => isset($classInfo['parent'])     ? safe_value($classInfo['parent'])     : safe_value(null),
                'interfaces'                   => isset($classInfo['interfaces']) && is_array($classInfo['interfaces']) ? array_values($classInfo['interfaces']) : array(),
                'traits'                       => isset($classInfo['traits'])     && is_array($classInfo['traits'])     ? array_values($classInfo['traits'])     : array(),
                'properties_info'              => $propertiesInfo,
                'properties_merged'            => $propertiesMerged,
                'constants_table'              => $constantsTable,
                'default_properties_table'     => $defaultInstTable  ? safe_value($defaultInstTable)  : null,
                'default_static_members_table' => $defaultStatTable  ? safe_value($defaultStatTable)  : null,
                'methods'                      => array(),
            );

            if (isset($classInfo['function_table']) && is_array($classInfo['function_table'])) {
                foreach ($classInfo['function_table'] as $methodName => $entry) {
                    if (!is_array($entry) || !isset($entry['op_array']) || !is_array($entry['op_array'])) {
                        continue;
                    }
                    $methodId = $classId . ':method:' . bin2hex((string)$methodName);
                    add_ir_op_array($ir, $methodId, 'method', $entry['op_array'], array(
                        'class'       => $classId,
                        'method_name' => safe_value($methodName),
                    ));
                    $ir['class_index'][$classId]['methods'][(string)$methodName] = $methodId;
                }
            }
        }
    }

    $ir['summary']['op_array_count'] = count($ir['op_arrays']);
    $ir['summary']['function_count'] = count($ir['function_index']);
    $ir['summary']['closure_count'] = count($ir['closure_index']);

    return $ir;
}

function export_op_array(array $opArray)
{
    $maxExportedLiterals = 60;
    $maxExportedOpcodes = 120;
    $opcodes = isset($opArray['opcodes']) && is_array($opArray['opcodes']) ? $opArray['opcodes'] : array();
    $literals = isset($opArray['literals']) && is_array($opArray['literals']) ? $opArray['literals'] : array();
    $vars = isset($opArray['vars']) && is_array($opArray['vars']) ? $opArray['vars'] : array();
    $closureReport = isset($opArray['closure_report']) && is_array($opArray['closure_report']) ? $opArray['closure_report'] : array();

    $exportedOpcodes = array();
    foreach ($opcodes as $index => $opcode) {
        if ($index >= $maxExportedOpcodes) {
            break;
        }
        $exportedOpcodes[] = array(
            'index' => $index,
            'line' => isset($opcode['lineno']) ? $opcode['lineno'] : null,
            'opcode' => isset($opcode['opcode']) ? $opcode['opcode'] : null,
            'opcode_name' => opcode_label($opcode),
            'op1_type' => isset($opcode['op1_type']) ? $opcode['op1_type'] : null,
            'op2_type' => isset($opcode['op2_type']) ? $opcode['op2_type'] : null,
            'result_type' => isset($opcode['result_type']) ? $opcode['result_type'] : null,
            'extended_value' => isset($opcode['extended_value']) ? $opcode['extended_value'] : null,
        );
    }

    $exportedLiterals = array();
    foreach ($literals as $index => $literal) {
        if ($index >= $maxExportedLiterals) {
            break;
        }
        $exportedLiterals[] = array(
            'index' => $index,
            'value' => describe_value($literal),
        );
    }

    return array(
        'function_name' => isset($opArray['function_name']) ? $opArray['function_name'] : null,
        'line_start' => isset($opArray['line_start']) ? $opArray['line_start'] : null,
        'line_end' => isset($opArray['line_end']) ? $opArray['line_end'] : null,
        'opcode_count' => count($opcodes),
        'literal_count' => count($literals),
        'exported_opcode_count' => count($exportedOpcodes),
        'exported_literal_count' => count($exportedLiterals),
        'var_count' => count($vars),
        'vars' => array_values($vars),
        'closure_report' => $closureReport,
        'literals' => $exportedLiterals,
        'opcodes' => $exportedOpcodes,
    );
}

function build_export_dump($sourcePath, array $dump)
{
    $opArray = isset($dump['op_array']) && is_array($dump['op_array']) ? $dump['op_array'] : array();
    $export = array(
        'source_file' => $sourcePath,
        'main' => export_op_array($opArray),
        'functions' => array(),
        'classes' => array(),
    );

    return $export;
}

function print_summary($path, array $export)
{
    $main = isset($export['main']) && is_array($export['main']) ? $export['main'] : array();
    $opcodes = isset($main['opcodes']) && is_array($main['opcodes']) ? $main['opcodes'] : array();
    $vars = isset($main['vars']) && is_array($main['vars']) ? $main['vars'] : array();

    echo "== ", $path, " ==\n";
    echo "lines: ", isset($main['line_start']) ? $main['line_start'] : '?', "-", isset($main['line_end']) ? $main['line_end'] : '?', "\n";
    echo "opcodes: ", isset($main['opcode_count']) ? $main['opcode_count'] : count($opcodes), " | literals: ", isset($main['literal_count']) ? $main['literal_count'] : 0, " | vars: ", count($vars), "\n";
    echo "exported preview: ", count($opcodes), " opcodes | ", isset($main['exported_literal_count']) ? $main['exported_literal_count'] : 0, " literals\n";
    if (isset($main['closure_report']) && is_array($main['closure_report'])) {
        $declared = isset($main['closure_report']['declared_lambdas']) ? $main['closure_report']['declared_lambdas'] : 0;
        $dumped = isset($main['closure_report']['dumped_closure_op_arrays']) ? $main['closure_report']['dumped_closure_op_arrays'] : 0;
        $missing = isset($main['closure_report']['missing']) ? $main['closure_report']['missing'] : 0;
        echo "closures: declared=", $declared, " | dumped=", $dumped, " | missing=", $missing, "\n";
    }

    if ($vars) {
        echo "vars: ", implode(', ', array_slice($vars, 0, 12));
        if (count($vars) > 12) {
            echo ", ...";
        }
        echo "\n";
    }

    echo "first opcodes:\n";
    $limit = min(12, count($opcodes));
    for ($index = 0; $index < $limit; $index++) {
        $opcode = $opcodes[$index];
        $line = isset($opcode['line']) ? $opcode['line'] : '?';
        $numeric = isset($opcode['opcode']) ? $opcode['opcode'] : '?';
        $label = isset($opcode['opcode_name']) ? $opcode['opcode_name'] : '#?';
        echo sprintf("  [%03d] line %-4s %-24s (%s)\n", $index, $line, $label, $numeric);
    }

    echo "\n";
}

function write_dump_outputs($resolved, array $rawDump)
{
    $normalizedDump = normalize_dump($rawDump);
    $dump = prepare_dump_for_output($normalizedDump, $resolved);
    $export = build_export_dump($resolved, $dump);
    $ir = build_decompile_ir($resolved, $dump);
    $outputPath = dump_output_path($resolved);
    $jsonOutputPath = dump_json_output_path($resolved);
    $serialized = print_r($dump, true);
    $json = json_encode($ir, JSON_PRETTY_PRINT | JSON_UNESCAPED_SLASHES);

    if ($serialized === false || file_put_contents($outputPath, $serialized . PHP_EOL) === false) {
        fwrite(STDERR, "Failed to write dump file: {$outputPath}\n");
        return false;
    }

    if ($json === false || file_put_contents($jsonOutputPath, $json . PHP_EOL) === false) {
        fwrite(STDERR, "Failed to write JSON dump file: {$jsonOutputPath}\n");
        return false;
    }

    print_summary($resolved, $export);
    echo "saved: ", $outputPath, "\n";
    echo "saved: ", $jsonOutputPath, "\n\n";
    return true;
}

function write_runtime_dump_outputs($resolved, array $rawDump)
{
    runtime_trace_stage($resolved, 'write:start');
    if (getenv('OPCODEDUMP_CLASS_DEBUG')) {
        $lines = array("before_filter");
        foreach (array('class_table', 'class_tabl') as $tableKey) {
            if (!isset($rawDump[$tableKey]) || !is_array($rawDump[$tableKey])) {
                continue;
            }
            foreach ($rawDump[$tableKey] as $className => $classEntry) {
                $lines[] = "class {$className}";
                foreach (array('function_table', 'function_tabl') as $methodTableKey) {
                    if (!isset($classEntry[$methodTableKey]) || !is_array($classEntry[$methodTableKey])) {
                        continue;
                    }
                    foreach ($classEntry[$methodTableKey] as $methodName => $methodEntry) {
                        $lines[] = "  method {$methodName} file=" . runtime_scalar(runtime_entry_filename($methodEntry));
                    }
                }
            }
        }
        file_put_contents(dirname($resolved) . DIRECTORY_SEPARATOR . '_class_debug.txt', implode(PHP_EOL, $lines) . PHP_EOL, FILE_APPEND);
    }
    runtime_trace_stage($resolved, 'write:before_filter');
    $rawDump = filter_runtime_dump($resolved, $rawDump);
    runtime_trace_stage($resolved, 'write:after_filter');
    if (getenv('OPCODEDUMP_CLASS_DEBUG')) {
        $lines = array("after_filter");
        foreach (array('class_table', 'class_tabl') as $tableKey) {
            if (!isset($rawDump[$tableKey]) || !is_array($rawDump[$tableKey])) {
                continue;
            }
            foreach ($rawDump[$tableKey] as $className => $classEntry) {
                $lines[] = "class {$className}";
                foreach (array('function_table', 'function_tabl') as $methodTableKey) {
                    if (!isset($classEntry[$methodTableKey]) || !is_array($classEntry[$methodTableKey])) {
                        continue;
                    }
                    foreach ($classEntry[$methodTableKey] as $methodName => $methodEntry) {
                        $lines[] = "  method {$methodName} file=" . runtime_scalar(runtime_entry_filename($methodEntry));
                    }
                }
            }
        }
        file_put_contents(dirname($resolved) . DIRECTORY_SEPARATOR . '_class_debug.txt', implode(PHP_EOL, $lines) . PHP_EOL, FILE_APPEND);
    }
    runtime_trace_stage($resolved, 'write:before_extract');
    $rawDump = extract_runtime_op_arrays($rawDump);
    runtime_trace_stage($resolved, 'write:after_extract');
    runtime_trace_stage($resolved, 'write:before_normalize');
    $normalizedDump = array();
    foreach ($rawDump as $key => $item) {
        runtime_trace_stage($resolved, 'write:normalize_key:' . (string)$key);
        $normalizedKey = normalize_key($key);
        if ($normalizedKey === 'class_table' && is_array($item)) {
            $normalizedDump[$normalizedKey] = array();
            foreach ($item as $className => $classInfo) {
                runtime_trace_stage($resolved, 'write:normalize_class:' . (string)$className);
                if (is_array($classInfo)) {
                    $normalizedClass = array();
                    foreach ($classInfo as $classKey => $classValue) {
                        runtime_trace_stage($resolved, 'write:normalize_class_key:' . (string)$className . ':' . (string)$classKey);
                        $normalizedClassKey = normalize_key($classKey);
                        if ($normalizedClassKey === 'function_table' && is_array($classValue)) {
                            $normalizedMethods = array();
                            foreach ($classValue as $methodName => $methodInfo) {
                                runtime_trace_stage($resolved, 'write:normalize_method:' . (string)$className . ':' . (string)$methodName);
                                if (is_array($methodInfo)) {
                                    $normalizedMethod = array();
                                    foreach ($methodInfo as $methodKey => $methodValue) {
                                        runtime_trace_stage($resolved, 'write:normalize_method_key:' . (string)$className . ':' . (string)$methodName . ':' . (string)$methodKey);
                                        $normalizedMethodKey = normalize_key($methodKey);
                                        if ($normalizedMethodKey === 'op_array' && is_array($methodValue)) {
                                            $normalizedOpArray = array();
                                            foreach ($methodValue as $opArrayKey => $opArrayValue) {
                                                runtime_trace_stage($resolved, 'write:normalize_oparray_key:' . (string)$className . ':' . (string)$methodName . ':' . (string)$opArrayKey);
                                                $normalizedOpArrayKey = normalize_key($opArrayKey);
                                                if ($normalizedOpArrayKey === 'literals' && is_array($opArrayValue)) {
                                                    $normalizedLiterals = array();
                                                    foreach ($opArrayValue as $literalIndex => $literalValue) {
                                                        runtime_trace_stage($resolved, 'write:normalize_literal:' . (string)$className . ':' . (string)$methodName . ':' . (string)$literalIndex);
                                                        if (is_array($literalValue)) {
                                                            if ((string)$literalIndex === '0' && ($methodName === 'ilii0' || $methodName === 'llo00')) {
                                                                $normalizedLiterals[$literalIndex] = normalize_dump($literalValue, 6);
                                                            } else {
                                                                $normalizedLiterals[$literalIndex] = array('__literal_array_skipped' => true);
                                                            }
                                                        } else {
                                                            $normalizedLiterals[$literalIndex] = normalize_dump($literalValue, 6);
                                                        }
                                                        runtime_trace_stage($resolved, 'write:normalize_literal_done:' . (string)$className . ':' . (string)$methodName . ':' . (string)$literalIndex);
                                                    }
                                                    $normalizedOpArray[$normalizedOpArrayKey] = $normalizedLiterals;
                                                } else {
                                                    $normalizedOpArray[$normalizedOpArrayKey] = normalize_dump($opArrayValue, 5);
                                                }
                                                runtime_trace_stage($resolved, 'write:normalize_oparray_key_done:' . (string)$className . ':' . (string)$methodName . ':' . (string)$opArrayKey);
                                            }
                                            $normalizedMethod[$normalizedMethodKey] = $normalizedOpArray;
                                        } else {
                                            $normalizedMethod[$normalizedMethodKey] = normalize_dump($methodValue, 4);
                                        }
                                        runtime_trace_stage($resolved, 'write:normalize_method_key_done:' . (string)$className . ':' . (string)$methodName . ':' . (string)$methodKey);
                                    }
                                    $normalizedMethods[normalize_key($methodName)] = $normalizedMethod;
                                } else {
                                    $normalizedMethods[normalize_key($methodName)] = normalize_dump($methodInfo, 3);
                                }
                                runtime_trace_stage($resolved, 'write:normalize_method_done:' . (string)$className . ':' . (string)$methodName);
                            }
                            $normalizedClass[$normalizedClassKey] = $normalizedMethods;
                        } else {
                            $normalizedClass[$normalizedClassKey] = normalize_dump($classValue, 2);
                        }
                        runtime_trace_stage($resolved, 'write:normalize_class_key_done:' . (string)$className . ':' . (string)$classKey);
                    }
                    $normalizedDump[$normalizedKey][normalize_key($className)] = $normalizedClass;
                } else {
                    $normalizedDump[$normalizedKey][normalize_key($className)] = normalize_dump($classInfo, 1);
                }
                runtime_trace_stage($resolved, 'write:normalize_class_done:' . (string)$className);
            }
        } else {
            $normalizedDump[$normalizedKey] = normalize_dump($item, 1);
        }
        runtime_trace_stage($resolved, 'write:normalize_key_done:' . (string)$key);
    }
    runtime_trace_stage($resolved, 'write:after_normalize');
    $outputPath = dump_output_path($resolved);
    $jsonOutputPath = dump_json_output_path($resolved);
    runtime_trace_stage($resolved, 'write:before_print_r');
    $serialized = print_r($normalizedDump, true);
    runtime_trace_stage($resolved, 'write:after_print_r');

    if ($serialized === false || file_put_contents($outputPath, $serialized . PHP_EOL) === false) {
        fwrite(STDERR, "Failed to write runtime dump file: {$outputPath}\n");
        return false;
    }

    runtime_trace_stage($resolved, 'write:before_json');
    if (!runtime_write_ir_file($jsonOutputPath, $resolved, $normalizedDump)) {
        fwrite(STDERR, "Failed to write runtime JSON dump file: {$jsonOutputPath}\n");
        return false;
    }
    runtime_trace_stage($resolved, 'write:after_json');

    $functions = isset($normalizedDump['function_table']) && is_array($normalizedDump['function_table']) ? count($normalizedDump['function_table']) : 0;
    $classes = isset($normalizedDump['class_table']) && is_array($normalizedDump['class_table']) ? count($normalizedDump['class_table']) : 0;
    $methods = 0;
    if (isset($normalizedDump['class_table']) && is_array($normalizedDump['class_table'])) {
        foreach ($normalizedDump['class_table'] as $classEntry) {
            if (isset($classEntry['function_table']) && is_array($classEntry['function_table'])) {
                $methods += count($classEntry['function_table']);
            }
        }
    }
    echo "== ", $resolved, " ==\n";
    echo "runtime opcodes: functions=", $functions, " | classes=", $classes, " | methods=", $methods, "\n";
    echo "saved: ", $outputPath, "\n";
    echo "saved: ", $jsonOutputPath, "\n\n";
    return true;
}

function runtime_json_encode($value)
{
    $encoded = json_encode($value, JSON_UNESCAPED_SLASHES);
    return $encoded === false ? 'null' : $encoded;
}

function runtime_write_json_kv($fh, $key, $value, $indent, &$first)
{
    fwrite($fh, $first ? "" : ",\n");
    $first = false;
    fwrite($fh, str_repeat(' ', $indent) . runtime_json_encode((string)$key) . ': ' . runtime_json_encode($value));
}

function runtime_write_json_op_array($fh, array $opArray, $indent)
{
    $first = true;
    fwrite($fh, "{\n");
    foreach (array('type', 'typ', 'function_name', 'filename', 'line_start', 'line_end', 'last', 'T', 'last_literal', 'last_var') as $key) {
        if (array_key_exists($key, $opArray)) {
            runtime_write_json_kv($fh, $key, runtime_json_scalar($opArray[$key]), $indent + 2, $first);
        }
    }

    fwrite($fh, $first ? "" : ",\n");
    $first = false;
    fwrite($fh, str_repeat(' ', $indent + 2) . "\"literals\": [");
    $litFirst = true;
    if (isset($opArray['literals']) && is_array($opArray['literals'])) {
        foreach ($opArray['literals'] as $index => $literal) {
            fwrite($fh, $litFirst ? "\n" : ",\n");
            $litFirst = false;
            fwrite($fh, str_repeat(' ', $indent + 4) . "{\"index\": " . runtime_json_encode((string)$index) . ", \"value\": " . runtime_json_encode(runtime_json_scalar($literal)) . "}");
        }
    }
    fwrite($fh, $litFirst ? "]" : "\n" . str_repeat(' ', $indent + 2) . "]");

    fwrite($fh, ",\n" . str_repeat(' ', $indent + 2) . "\"opcodes\": [");
    $opFirst = true;
    if (isset($opArray['opcodes']) && is_array($opArray['opcodes'])) {
        foreach ($opArray['opcodes'] as $index => $opcode) {
            if (!is_array($opcode)) {
                continue;
            }
            fwrite($fh, $opFirst ? "\n" : ",\n");
            $opFirst = false;
            fwrite($fh, str_repeat(' ', $indent + 4) . "{");
            $entryFirst = true;
            runtime_write_json_kv($fh, 'index', (string)$index, 0, $entryFirst);
            foreach ($opcode as $key => $value) {
                if (is_null($value) || is_scalar($value)) {
                    runtime_write_json_kv($fh, $key, runtime_json_scalar($value), 0, $entryFirst);
                }
            }
            fwrite($fh, "}");
        }
    }
    fwrite($fh, $opFirst ? "]" : "\n" . str_repeat(' ', $indent + 2) . "]");

    fwrite($fh, "\n" . str_repeat(' ', $indent) . "}");
}

function runtime_write_json_file($path, $resolved, array $dump)
{
    $fh = fopen($path, 'wb');
    if (!$fh) {
        return false;
    }
    fwrite($fh, "{\n");
    fwrite($fh, "  \"format\": \"ic71dump-runtime-opcodes-v1\",\n");
    fwrite($fh, "  \"source_file\": " . runtime_json_encode($resolved) . ",\n");
    fwrite($fh, "  \"functions\": [");
    $firstFunction = true;
    if (isset($dump['function_table']) && is_array($dump['function_table'])) {
        foreach ($dump['function_table'] as $name => $entry) {
            if (!isset($entry['op_array']) || !is_array($entry['op_array'])) {
                continue;
            }
            fwrite($fh, $firstFunction ? "\n" : ",\n");
            $firstFunction = false;
            fwrite($fh, "    {\"name\": " . runtime_json_encode(runtime_json_scalar($name)) . ", \"op_array\": ");
            runtime_write_json_op_array($fh, $entry['op_array'], 4);
            fwrite($fh, "}");
        }
    }
    fwrite($fh, $firstFunction ? "],\n" : "\n  ],\n");

    fwrite($fh, "  \"classes\": [");
    $firstClass = true;
    if (isset($dump['class_table']) && is_array($dump['class_table'])) {
        foreach ($dump['class_table'] as $className => $classEntry) {
            if (!isset($classEntry['function_table']) || !is_array($classEntry['function_table'])) {
                continue;
            }
            fwrite($fh, $firstClass ? "\n" : ",\n");
            $firstClass = false;
            fwrite($fh, "    {\"name\": " . runtime_json_encode(runtime_json_scalar($className)) . ", \"methods\": [");
            $firstMethod = true;
            foreach ($classEntry['function_table'] as $methodName => $methodEntry) {
                if (!isset($methodEntry['op_array']) || !is_array($methodEntry['op_array'])) {
                    continue;
                }
                fwrite($fh, $firstMethod ? "\n" : ",\n");
                $firstMethod = false;
                fwrite($fh, "      {\"name\": " . runtime_json_encode(runtime_json_scalar($methodName)) . ", \"op_array\": ");
                runtime_write_json_op_array($fh, $methodEntry['op_array'], 6);
                fwrite($fh, "}");
            }
            fwrite($fh, $firstMethod ? "]}" : "\n    ]}");
        }
    }
    fwrite($fh, $firstClass ? "]\n" : "\n  ]\n");
    fwrite($fh, "}\n");
    fclose($fh);
    return true;
}

function runtime_hex_id($value)
{
    return bin2hex((string)$value);
}

function runtime_value_ir($value, $_depth = 0)
{
    if (is_null($value)) {
        return array('type' => 'null', 'value' => null);
    }
    if (is_bool($value)) {
        return array('type' => 'bool', 'value' => $value);
    }
    if (is_int($value)) {
        return array('type' => 'int', 'value' => $value);
    }
    if (is_float($value)) {
        return array('type' => 'float', 'value' => $value);
    }
    if (is_string($value)) {
        $out = array(
            'type'   => 'string',
            'length' => strlen($value),
        );
        if (is_printable_string($value)) {
            $out['repr']  = var_export($value, true);
            $out['value'] = $value;
        } else {
            $out['hex']    = bin2hex($value);
            $out['base64'] = base64_encode($value);
        }
        return $out;
    }
    if (is_array($value)) {
        if ($_depth >= 8) {
            return array('type' => 'array', 'count' => count($value), 'value' => '(depth limit)');
        }
        $items = array();
        $count = 0;
        foreach ($value as $k => $item) {
            $items[$k] = runtime_value_ir($item, $_depth + 1);
            if (++$count >= 50000) {
                $items['...'] = array('type' => 'string', 'repr' => '(truncated)');
                break;
            }
        }
        return array('type' => 'array', 'count' => count($value), 'value' => $items);
    }
    return array('type' => gettype($value), 'repr' => runtime_scalar($value));
}

function runtime_clean_string($value)
{
    if (is_string($value)) {
        return $value;
    }
    if (is_null($value)) {
        return null;
    }
    return runtime_scalar($value);
}

function runtime_operand_ir(array $opcode, $prefix, $cvBase = null, array $vars = array())
{
    $literalKey = $prefix . '.literal';
    $cvNameKey = $prefix . '.cv_name';
    $opType = isset($opcode[$prefix . '_type']) ? (int)$opcode[$prefix . '_type'] : null;
    $varVal = isset($opcode[$prefix . '.var']) ? (int)$opcode[$prefix . '.var'] : null;
    $cvNameRaw = isset($opcode[$cvNameKey]) ? $opcode[$cvNameKey] : null;
    if ($cvNameRaw === null && $opType === 16 && $cvBase !== null) {
        $cvNameRaw = runtime_cv_name($varVal, $cvBase, $vars);
    }
    $operand = array(
        'type' => $opType,
        'type_name' => isset($opcode[$prefix . '_type_name']) ? runtime_clean_string($opcode[$prefix . '_type_name']) : null,
        'constant' => isset($opcode[$prefix . '.constant']) ? (int)$opcode[$prefix . '.constant'] : null,
        'var' => $varVal,
        'num' => isset($opcode[$prefix . '.num']) ? (int)$opcode[$prefix . '.num'] : null,
        'opline_num' => isset($opcode[$prefix . '.opline_num']) ? (int)$opcode[$prefix . '.opline_num'] : null,
        'cv_name' => $cvNameRaw !== null ? runtime_value_ir($cvNameRaw) : null,
    );
    if (array_key_exists($literalKey, $opcode)) {
        $operand['literal'] = runtime_value_ir($opcode[$literalKey]);
    }
    foreach (array(
        'jump_target',
        'jump_target_raw',
        'jump_target_line_gap',
        'jump_target_source',
        'raw_u32',
        'ioncube_has_desc',
        'ioncube_flag',
        'ioncube_key_byte',
        'ioncube_key_dword',
    ) as $suffix) {
        $key = $prefix . '.' . $suffix;
        if (array_key_exists($key, $opcode)) {
            $operand[$suffix] = $opcode[$key];
        }
    }
    return $operand;
}

function runtime_opcode_ir(array $opcode, $index, $cvBase = null, array $vars = array())
{
    $name = opcode_label($opcode);
    $linenoRaw = isset($opcode['lineno']) ? (int)$opcode['lineno'] : null;
    $lineno = $linenoRaw !== null ? ($linenoRaw & ~0x600000) : null;
    $extVal = isset($opcode['extended_value']) ? (int)$opcode['extended_value'] : null;
    $ir = array(
        'index' => (int)$index,
        'line' => $lineno,
        'lineno_raw' => $linenoRaw !== $lineno ? $linenoRaw : null,
        'opcode' => isset($opcode['opcode']) ? (int)$opcode['opcode'] : null,
        'opcode_name' => $name,
        'extended_value' => $extVal,
        'extended_value_decoded' => decode_extended_value($name, $extVal),
        'op1' => runtime_operand_ir($opcode, 'op1', $cvBase, $vars),
        'op2' => runtime_operand_ir($opcode, 'op2', $cvBase, $vars),
        'result' => runtime_operand_ir($opcode, 'result', $cvBase, $vars),
        'jump_targets_raw' => opcode_jump_targets_raw($opcode, $index),
        'jump_targets' => opcode_jump_targets($opcode, $index),
        'is_call' => in_array($name, array('ZEND_INIT_FCALL', 'ZEND_INIT_FCALL_BY_NAME', 'ZEND_INIT_METHOD_CALL', 'ZEND_INIT_STATIC_METHOD_CALL', 'ZEND_DO_FCALL', 'ZEND_DO_FCALL_BY_NAME'), true),
        'is_include_or_eval' => $name === 'ZEND_INCLUDE_OR_EVAL',
        'is_lambda_declare' => $name === 'ZEND_DECLARE_LAMBDA_FUNCTION',
    );
    if ($name === 'ZEND_JMPZNZ' && isset($opcode['jmpznz_true_opline'])) {
        $ir['jmpznz_true_opline'] = (int)$opcode['jmpznz_true_opline'];
    }
    if (!empty($opcode['decode_failed'])) {
        $ir['decode_failed'] = true;
    }
    return $ir;
}

function runtime_write_pretty_json_value($fh, $value, $indent = 0)
{
    $json = json_encode($value, JSON_PRETTY_PRINT | JSON_UNESCAPED_SLASHES);
    if ($json === false) {
        $json = 'null';
    }
    if ($indent > 0) {
        $pad = str_repeat(' ', $indent);
        $json = preg_replace('/^/m', $pad, $json);
        $json = substr($json, $indent);
    }
    fwrite($fh, $json);
}

function runtime_compute_cv_base(array $opcodes)
{
    $minCv = null;
    foreach ($opcodes as $opcode) {
        if (!is_array($opcode)) continue;
        foreach (array('op1', 'op2', 'result') as $prefix) {
            $typeKey = $prefix . '_type';
            if (!isset($opcode[$typeKey]) || (int)$opcode[$typeKey] !== 16) continue; // IS_CV = 16
            $varKey = $prefix . '.var';
            if (!isset($opcode[$varKey])) continue;
            $v = (int)$opcode[$varKey];
            if ($v < 0) continue;
            if ($minCv === null || $v < $minCv) $minCv = $v;
        }
    }
    return $minCv;
}

function runtime_cv_name($varVal, $cvBase, $vars)
{
    if ($varVal === null || $cvBase === null || !is_array($vars) || empty($vars)) return null;
    $diff = (int)$varVal - (int)$cvBase;
    if ($diff < 0 || $diff % 16 !== 0) return null;
    $idx = $diff / 16;
    return isset($vars[$idx]) ? (string)$vars[$idx] : null;
}

function runtime_write_ir_op_array($fh, $id, $kind, array $opArray, array $meta, $indent)
{
    $literals = isset($opArray['literals']) && is_array($opArray['literals']) ? $opArray['literals'] : array();
    $opcodes = isset($opArray['opcodes']) && is_array($opArray['opcodes']) ? $opArray['opcodes'] : array();
    $fnFlags = isset($opArray['fn_flags']) ? (int)$opArray['fn_flags'] : null;
    $pad = str_repeat(' ', $indent);
    $pad2 = str_repeat(' ', $indent + 2);

    fwrite($fh, "{\n");
    $fields = array(
        'id' => $id,
        'kind' => $kind,
        'meta' => $meta,
        'function_name' => isset($opArray['function_name']) ? runtime_value_ir($opArray['function_name']) : runtime_value_ir(null),
        'filename' => isset($opArray['filename']) ? runtime_value_ir($opArray['filename']) : runtime_value_ir(null),
        'scope' => isset($opArray['scope']) ? runtime_value_ir($opArray['scope']) : runtime_value_ir(null),
        'line_start' => isset($opArray['line_start']) ? (int)$opArray['line_start'] : null,
        'line_end' => isset($opArray['line_end']) ? (int)$opArray['line_end'] : null,
        'fn_flags' => $fnFlags,
        'fn_flags_decoded' => $fnFlags !== null ? decode_fn_flags($fnFlags) : null,
        'num_args' => isset($opArray['num_args']) ? (int)$opArray['num_args'] : null,
        'required_num_args' => isset($opArray['required_num_args']) ? (int)$opArray['required_num_args'] : null,
        'arg_info' => (isset($opArray['arg_info']) && is_array($opArray['arg_info']))
            ? arg_info_ir($opArray['arg_info'],
                isset($opArray['num_args']) ? (int)$opArray['num_args'] : null,
                isset($opArray['required_num_args']) ? (int)$opArray['required_num_args'] : null)
            : array(),
        'return_type_info' => (isset($opArray['return_type_info']) && is_array($opArray['return_type_info']))
            ? return_type_ir($opArray['return_type_info'])
            : ((isset($opArray['return_type_inf']) && is_array($opArray['return_type_inf']))
                ? return_type_ir($opArray['return_type_inf'])
                : null),
        'doc_comment' => isset($opArray['doc_comment'])
            ? runtime_value_ir($opArray['doc_comment'])
            : runtime_value_ir(null),
        'vars' => isset($opArray['vars']) ? runtime_value_ir($opArray['vars']) : runtime_value_ir(null),
        'last_var' => isset($opArray['last_var']) ? (int)$opArray['last_var'] : null,
        'T' => isset($opArray['T']) ? (int)$opArray['T'] : null,
        'ioncube_jump_remap_enabled' => !empty($opArray['ioncube_jump_remap_enabled']),
        'ioncube_jump_remap_attempted' => isset($opArray['ioncube_jump_remap_attempted']) ? (int)$opArray['ioncube_jump_remap_attempted'] : 0,
        'ioncube_jump_remap_count' => isset($opArray['ioncube_jump_remap_count']) ? (int)$opArray['ioncube_jump_remap_count'] : 0,
        'ioncube_desc_words' => isset($opArray['ioncube_desc_words']) ? runtime_value_ir($opArray['ioncube_desc_words']) : runtime_value_ir(null),
        'ioncube_jump_map_a' => isset($opArray['ioncube_jump_map_a']) ? runtime_value_ir($opArray['ioncube_jump_map_a']) : runtime_value_ir(null),
        'ioncube_jump_map_b' => isset($opArray['ioncube_jump_map_b']) ? runtime_value_ir($opArray['ioncube_jump_map_b']) : runtime_value_ir(null),
        'static_variables' => isset($opArray['static_variables']) ? runtime_value_ir($opArray['static_variables']) : runtime_value_ir(null),
        'try_catch' => isset($opArray['try_catch_array']) && is_array($opArray['try_catch_array']) ? try_catch_ir($opArray['try_catch_array']) : array(),
        'live_range' => isset($opArray['live_range']) && is_array($opArray['live_range']) ? live_range_ir($opArray['live_range']) : array(),
    );
    $first = true;
    foreach ($fields as $key => $value) {
        fwrite($fh, $first ? '' : ",\n");
        $first = false;
        fwrite($fh, $pad2 . runtime_json_encode($key) . ': ');
        runtime_write_pretty_json_value($fh, $value, $indent + 2);
    }

    fwrite($fh, ",\n" . $pad2 . "\"literals\": [");
    $firstLiteral = true;
    foreach ($literals as $index => $literal) {
        fwrite($fh, $firstLiteral ? "\n" : ",\n");
        $firstLiteral = false;
        fwrite($fh, str_repeat(' ', $indent + 4));
        runtime_write_pretty_json_value($fh, array_merge(array('index' => (int)$index), runtime_value_ir($literal)), $indent + 4);
    }
    fwrite($fh, $firstLiteral ? "]" : "\n" . $pad2 . "]");

    $varsRaw = isset($opArray['vars']) && is_array($opArray['vars']) ? $opArray['vars'] : array();
    $cvBase = runtime_compute_cv_base($opcodes);

    fwrite($fh, ",\n" . $pad2 . "\"opcodes\": [");
    $firstOpcode = true;
    foreach ($opcodes as $index => $opcode) {
        if (!is_array($opcode)) {
            continue;
        }
        fwrite($fh, $firstOpcode ? "\n" : ",\n");
        $firstOpcode = false;
        fwrite($fh, str_repeat(' ', $indent + 4));
        runtime_write_pretty_json_value($fh, runtime_opcode_ir($opcode, $index, $cvBase, $varsRaw), $indent + 4);
    }
    fwrite($fh, $firstOpcode ? "]" : "\n" . $pad2 . "]");

    fwrite($fh, ",\n" . $pad2 . "\"cfg\": ");
    runtime_write_pretty_json_value($fh, build_cfg($opcodes), $indent + 2);
    fwrite($fh, ",\n" . $pad2 . "\"analysis\": ");
    runtime_write_pretty_json_value($fh, array(
        'opcode_stats' => build_opcode_stats($opcodes),
        'literal_xrefs' => build_literal_xrefs($opcodes),
        'sites' => build_decompile_sites($opcodes),
    ), $indent + 2);
    fwrite($fh, ",\n" . $pad2 . "\"closure_report\": []\n");
    fwrite($fh, $pad . "}");
}

function runtime_write_ir_file($path, $resolved, array $dump)
{
    $functionEntries = isset($dump['function_table']) && is_array($dump['function_table']) ? $dump['function_table'] : array();
    $classEntries = isset($dump['class_table']) && is_array($dump['class_table']) ? $dump['class_table'] : array();
    $hasRealMain = isset($dump['op_array']) && is_array($dump['op_array']) &&
        (array_key_exists('opcodes', $dump['op_array']) || array_key_exists('last', $dump['op_array']));
    $opArrayCount = $hasRealMain ? 1 : 1; // real or synthetic runtime entry
    $functionCount = 0;
    $classCount = count($classEntries);
    foreach ($functionEntries as $entry) {
        if (isset($entry['op_array']) && is_array($entry['op_array'])) {
            $opArrayCount++;
            $functionCount++;
        }
    }
    foreach ($classEntries as $classEntry) {
        if (!isset($classEntry['function_table']) || !is_array($classEntry['function_table'])) {
            continue;
        }
        foreach ($classEntry['function_table'] as $methodEntry) {
            if (isset($methodEntry['op_array']) && is_array($methodEntry['op_array'])) {
                $opArrayCount++;
            }
        }
    }

    $fh = fopen($path, 'wb');
    if (!$fh) {
        return false;
    }
    fwrite($fh, "{\n");
    fwrite($fh, "  \"format\": \"ic71dump-ir-v1\",\n");
    fwrite($fh, "  \"source_file\": " . runtime_json_encode($resolved) . ",\n");
    fwrite($fh, "  \"summary\": ");
    runtime_write_pretty_json_value($fh, array(
        'op_array_count' => $opArrayCount,
        'function_count' => $functionCount,
        'closure_count' => 0,
        'class_count' => $classCount,
    ), 2);
    fwrite($fh, ",\n  \"entry\": \"main\",\n");
    fwrite($fh, "  \"op_arrays\": {");

    fwrite($fh, "\n    \"main\": ");
    if ($hasRealMain) {
        runtime_write_ir_op_array($fh, 'main', 'main', $dump['op_array'], array(
            'source' => 'runtime_capture',
            'synthetic' => false,
        ), 4);
    } else {
        $syntheticMain = array(
            'id' => 'main',
            'kind' => 'main',
            'meta' => array(
                'synthetic' => true,
                'source' => 'runtime_capture',
                'reason' => 'ionCube runtime capture exposes functions/classes but not a stable top-level op_array',
            ),
            'function_name' => runtime_value_ir(null),
            'filename' => runtime_value_ir($resolved),
            'scope' => runtime_value_ir(null),
            'line_start' => null,
            'line_end' => null,
            'fn_flags' => null,
            'fn_flags_decoded' => null,
            'num_args' => 0,
            'required_num_args' => 0,
            'arg_info' => array(),
            'return_type_info' => null,
            'doc_comment' => runtime_value_ir(null),
            'vars' => runtime_value_ir(null),
            'last_var' => 0,
            'T' => 0,
            'static_variables' => runtime_value_ir(null),
            'try_catch' => array(),
            'live_range' => array(),
            'literals' => array(),
            'opcodes' => array(),
            'cfg' => array('blocks' => array(), 'edges' => array()),
            'analysis' => array(
                'opcode_stats' => array(),
                'literal_xrefs' => array(),
                'sites' => array(
                    'calls' => array(),
                    'include_eval' => array(),
                    'lambda_declarations' => array(),
                    'assignments' => array(),
                    'returns' => array(),
                ),
            ),
            'closure_report' => array(),
        );
        runtime_write_pretty_json_value($fh, $syntheticMain, 4);
    }

    $firstOpArray = false;
    foreach ($functionEntries as $name => $entry) {
        if (!isset($entry['op_array']) || !is_array($entry['op_array'])) {
            continue;
        }
        $id = 'function:' . runtime_hex_id($name);
        fwrite($fh, $firstOpArray ? "\n" : ",\n");
        $firstOpArray = false;
        fwrite($fh, "    " . runtime_json_encode($id) . ": ");
        runtime_write_ir_op_array($fh, $id, 'function', $entry['op_array'], array(
            'function_table_key' => runtime_value_ir($name),
            'function_table_key_hex' => runtime_hex_id($name),
        ), 4);
    }
    foreach ($classEntries as $className => $classEntry) {
        if (!isset($classEntry['function_table']) || !is_array($classEntry['function_table'])) {
            continue;
        }
        $classId = 'class:' . runtime_hex_id($className);
        foreach ($classEntry['function_table'] as $methodName => $methodEntry) {
            if (!isset($methodEntry['op_array']) || !is_array($methodEntry['op_array'])) {
                continue;
            }
            $methodId = $classId . ':method:' . runtime_hex_id($methodName);
            fwrite($fh, $firstOpArray ? "\n" : ",\n");
            $firstOpArray = false;
            fwrite($fh, "    " . runtime_json_encode($methodId) . ": ");
            runtime_write_ir_op_array($fh, $methodId, 'method', $methodEntry['op_array'], array(
                'class' => $classId,
                'method_name' => runtime_value_ir($methodName),
            ), 4);
        }
    }
    fwrite($fh, $firstOpArray ? "},\n" : "\n  },\n");

    fwrite($fh, "  \"function_index\": {");
    $first = true;
    foreach ($functionEntries as $name => $entry) {
        if (!isset($entry['op_array']) || !is_array($entry['op_array'])) {
            continue;
        }
        $hex = runtime_hex_id($name);
        fwrite($fh, $first ? "\n" : ",\n");
        $first = false;
        fwrite($fh, "    " . runtime_json_encode($hex) . ": " . runtime_json_encode('function:' . $hex));
    }
    fwrite($fh, $first ? "},\n" : "\n  },\n");
    fwrite($fh, "  \"closure_index\": {},\n");
    fwrite($fh, "  \"class_index\": {");
    $firstClass = true;
    foreach ($classEntries as $className => $classEntry) {
        $classId = 'class:' . runtime_hex_id($className);
        fwrite($fh, $firstClass ? "\n" : ",\n");
        $firstClass = false;
        fwrite($fh, "    " . runtime_json_encode($classId) . ": {\n");
        fwrite($fh, "      \"name\": ");
        runtime_write_pretty_json_value($fh, runtime_value_ir($className), 6);
        $ceFlags = isset($classEntry['ce_flags']) ? (int)$classEntry['ce_flags'] : null;
        fwrite($fh, ",\n      \"ce_flags\": " . runtime_json_encode($ceFlags));
        fwrite($fh, ",\n      \"ce_flags_decoded\": ");
        runtime_write_pretty_json_value($fh, $ceFlags !== null ? decode_ce_flags($ceFlags) : null, 6);
        fwrite($fh, ",\n      \"parent\": ");
        runtime_write_pretty_json_value($fh, runtime_value_ir(isset($classEntry['parent']) ? $classEntry['parent'] : null), 6);
        fwrite($fh, ",\n      \"interfaces\": ");
        runtime_write_pretty_json_value($fh, isset($classEntry['interfaces']) && is_array($classEntry['interfaces']) ? array_values($classEntry['interfaces']) : array(), 6);
        fwrite($fh, ",\n      \"traits\": ");
        runtime_write_pretty_json_value($fh, isset($classEntry['traits']) && is_array($classEntry['traits']) ? array_values($classEntry['traits']) : array(), 6);
        fwrite($fh, ",\n      \"is_ioncube_internal\": " . (is_ioncube_helper_class($className) ? 'true' : 'false'));
        fwrite($fh, ",\n      \"constants_table\": ");
        $runtimeConstants = array();
        if (isset($classEntry['constants_table']) && is_array($classEntry['constants_table'])) {
            foreach ($classEntry['constants_table'] as $constName => $constInfo) {
                if (is_array($constInfo)) {
                    $runtimeConstants[(string)$constName] = array(
                        'value'       => array_key_exists('value', $constInfo)       ? runtime_value_ir($constInfo['value'])       : null,
                        'doc_comment' => array_key_exists('doc_comment', $constInfo) ? runtime_value_ir($constInfo['doc_comment']) : runtime_value_ir(null),
                        'ce'          => array_key_exists('ce', $constInfo)          ? runtime_value_ir($constInfo['ce'])          : runtime_value_ir(null),
                    );
                } else {
                    $runtimeConstants[(string)$constName] = array('value' => runtime_value_ir($constInfo));
                }
            }
        }
        runtime_write_pretty_json_value($fh, $runtimeConstants, 6);
        fwrite($fh, ",\n      \"properties_info\": ");
        $runtimeProperties = array();
        if (isset($classEntry['properties_info']) && is_array($classEntry['properties_info'])) {
            $defaultInstTable  = isset($classEntry['default_properties_table'])     && is_array($classEntry['default_properties_table'])     ? $classEntry['default_properties_table']     : array();
            $defaultStatTable  = isset($classEntry['default_static_members_table']) && is_array($classEntry['default_static_members_table']) ? $classEntry['default_static_members_table'] : array();
            $instIdx = 0;
            $instanceProps = array();
            $staticProps   = array();
            foreach ($classEntry['properties_info'] as $propName => $propInfo) {
                if (!is_array($propInfo)) continue;
                $propFlags = isset($propInfo['flags']) ? (int)$propInfo['flags'] : null;
                $isStatic  = $propFlags !== null && ($propFlags & 0x10) !== 0; // ZEND_ACC_STATIC
                if ($isStatic) { $staticProps[$propName]   = $propInfo; }
                else           { $instanceProps[$propName] = $propInfo; }
            }
            uasort($instanceProps, function ($a, $b) {
                $oa = isset($a['offset']) ? (int)$a['offset'] : 0;
                $ob = isset($b['offset']) ? (int)$b['offset'] : 0;
                return $oa - $ob;
            });
            foreach ($instanceProps as $propName => $propInfo) {
                $propFlags = isset($propInfo['flags']) ? (int)$propInfo['flags'] : null;
                $runtimeProperties[(string)$propName] = array(
                    'flags'         => $propFlags,
                    'flags_decoded' => $propFlags !== null ? decode_property_flags($propFlags) : null,
                    'offset'        => isset($propInfo['offset']) ? (int)$propInfo['offset'] : null,
                    'is_static'     => false,
                    'default_value' => array_key_exists($instIdx, $defaultInstTable) ? runtime_value_ir($defaultInstTable[$instIdx]) : null,
                    'doc_comment'   => isset($propInfo['doc_comment']) ? runtime_value_ir($propInfo['doc_comment']) : runtime_value_ir(null),
                    'ce'            => isset($propInfo['ce']) ? runtime_value_ir($propInfo['ce']) : (isset($propInfo['c']) ? runtime_value_ir($propInfo['c']) : runtime_value_ir(null)),
                );
                $instIdx++;
            }
            foreach ($staticProps as $propName => $propInfo) {
                $propFlags  = isset($propInfo['flags']) ? (int)$propInfo['flags'] : null;
                $propOffset = isset($propInfo['offset']) ? (int)$propInfo['offset'] : -1;
                $runtimeProperties[(string)$propName] = array(
                    'flags'         => $propFlags,
                    'flags_decoded' => $propFlags !== null ? decode_property_flags($propFlags) : null,
                    'offset'        => $propOffset,
                    'is_static'     => true,
                    'default_value' => ($propOffset >= 0 && array_key_exists($propOffset, $defaultStatTable)) ? runtime_value_ir($defaultStatTable[$propOffset]) : null,
                    'doc_comment'   => isset($propInfo['doc_comment']) ? runtime_value_ir($propInfo['doc_comment']) : runtime_value_ir(null),
                    'ce'            => isset($propInfo['ce']) ? runtime_value_ir($propInfo['ce']) : (isset($propInfo['c']) ? runtime_value_ir($propInfo['c']) : runtime_value_ir(null)),
                );
            }
        }
        runtime_write_pretty_json_value($fh, $runtimeProperties, 6);
        fwrite($fh, ",\n      \"methods\": {");
        $firstMethod = true;
        if (isset($classEntry['function_table']) && is_array($classEntry['function_table'])) {
            foreach ($classEntry['function_table'] as $methodName => $methodEntry) {
                if (!isset($methodEntry['op_array']) || !is_array($methodEntry['op_array'])) {
                    continue;
                }
                fwrite($fh, $firstMethod ? "\n" : ",\n");
                $firstMethod = false;
                fwrite($fh, "        " . runtime_json_encode((string)$methodName) . ": " . runtime_json_encode($classId . ':method:' . runtime_hex_id($methodName)));
            }
        }
        fwrite($fh, $firstMethod ? "}\n    }" : "\n      }\n    }");
    }
    fwrite($fh, $firstClass ? "}\n" : "\n  }\n");
    fwrite($fh, "}\n");
    fclose($fh);
    return true;
}

function runtime_json_value($value)
{
    if (is_null($value) || is_bool($value) || is_int($value) || is_float($value) || is_string($value)) {
        return runtime_json_scalar($value);
    }
    if (!is_array($value)) {
        return null;
    }
    $out = array();
    foreach ($value as $key => $item) {
        $out[$key] = runtime_json_value($item);
    }
    return $out;
}

function runtime_json_scalar($value)
{
    return runtime_scalar($value);
}

function runtime_json_op_array(array $opArray)
{
    $out = array();
    foreach (array('type', 'typ', 'function_name', 'filename', 'line_start', 'line_end', 'last', 'T', 'last_literal', 'last_var') as $key) {
        if (array_key_exists($key, $opArray)) {
            $value = $opArray[$key];
            $out[$key] = runtime_json_scalar($value);
        }
    }

    $out['literals'] = array();
    if (isset($opArray['literals']) && is_array($opArray['literals'])) {
        foreach ($opArray['literals'] as $index => $literal) {
            $out['literals'][] = array(
                'index' => $index,
                'value' => is_array($literal) ? null : runtime_json_scalar($literal),
            );
        }
    }

    $out['opcodes'] = array();
    if (isset($opArray['opcodes']) && is_array($opArray['opcodes'])) {
        foreach ($opArray['opcodes'] as $index => $opcode) {
            if (!is_array($opcode)) {
                continue;
            }
            $entry = array('index' => $index);
            foreach ($opcode as $key => $value) {
                if (is_null($value) || is_scalar($value)) {
                    $entry[$key] = runtime_json_scalar($value);
                }
            }
            $out['opcodes'][] = $entry;
        }
    }

    $out['vars'] = array();
    if (isset($opArray['vars']) && is_array($opArray['vars'])) {
        foreach ($opArray['vars'] as $index => $var) {
            $out['vars'][] = array(
                'index' => $index,
                'name' => is_array($var) ? null : runtime_json_scalar($var),
            );
        }
    }

    return $out;
}

function build_runtime_opcode_json($resolved, array $dump)
{
    $out = array(
        'format' => 'ic71dump-runtime-opcodes-v1',
        'source_file' => $resolved,
        'main' => isset($dump['op_array']) && is_array($dump['op_array']) ? runtime_json_op_array($dump['op_array']) : array(),
        'functions' => array(),
        'classes' => array(),
    );

    if (isset($dump['function_table']) && is_array($dump['function_table'])) {
        foreach ($dump['function_table'] as $name => $entry) {
            if (isset($entry['op_array']) && is_array($entry['op_array'])) {
                $out['functions'][] = array(
                    'name' => runtime_json_scalar($name),
                    'op_array' => runtime_json_op_array($entry['op_array']),
                );
            }
        }
    }

    if (isset($dump['class_table']) && is_array($dump['class_table'])) {
        foreach ($dump['class_table'] as $className => $classEntry) {
            $classOut = array(
                'name' => runtime_json_scalar($className),
                'methods' => array(),
            );
            if (isset($classEntry['function_table']) && is_array($classEntry['function_table'])) {
                foreach ($classEntry['function_table'] as $methodName => $methodEntry) {
                    if (isset($methodEntry['op_array']) && is_array($methodEntry['op_array'])) {
                        $classOut['methods'][] = array(
                            'name' => runtime_json_scalar($methodName),
                            'op_array' => runtime_json_op_array($methodEntry['op_array']),
                        );
                    }
                }
            }
            if ($classOut['methods']) {
                $out['classes'][] = $classOut;
            }
        }
    }

    return $out;
}

function runtime_scalar($value)
{
    if (is_null($value)) {
        return 'NULL';
    }
    if (is_bool($value)) {
        return $value ? 'true' : 'false';
    }
    if (is_int($value) || is_float($value)) {
        return (string)$value;
    }
    if (is_string($value)) {
        return var_export($value, true);
    }
    return '[' . gettype($value) . ']';
}

function runtime_write_op_array_text(array &$lines, $label, array $opArray)
{
    $lines[] = $label;
    foreach (array('type', 'typ', 'function_name', 'filename', 'line_start', 'line_end', 'last', 'T', 'last_literal', 'last_var') as $key) {
        if (array_key_exists($key, $opArray)) {
            $lines[] = '  ' . $key . ': ' . runtime_scalar($opArray[$key]);
        }
    }

    $literals = isset($opArray['literals']) && is_array($opArray['literals']) ? $opArray['literals'] : array();
    $lines[] = '  literals: ' . count($literals);
    foreach ($literals as $index => $literal) {
        $lines[] = '    [' . $index . '] ' . runtime_scalar($literal);
    }

    $opcodes = isset($opArray['opcodes']) && is_array($opArray['opcodes']) ? $opArray['opcodes'] : array();
    $lines[] = '  opcodes: ' . count($opcodes);
    foreach ($opcodes as $index => $opcode) {
        if (!is_array($opcode)) {
            continue;
        }
        $parts = array();
        foreach ($opcode as $key => $value) {
            if (is_scalar($value) || $value === null) {
                $parts[] = $key . '=' . runtime_scalar($value);
            }
        }
        $lines[] = '    [' . $index . '] ' . implode(' ', $parts);
    }
    $lines[] = '';
}

function runtime_text_dump(array $rawDump)
{
    $lines = array();
    $lines[] = 'Runtime opcode dump';
    if (isset($rawDump['filename'])) {
        $lines[] = 'filename: ' . runtime_scalar($rawDump['filename']);
    }
    $lines[] = '';

    if (isset($rawDump['op_array']) && is_array($rawDump['op_array']) && $rawDump['op_array']) {
        runtime_write_op_array_text($lines, 'main', $rawDump['op_array']);
    }

    if (isset($rawDump['function_table']) && is_array($rawDump['function_table'])) {
        foreach ($rawDump['function_table'] as $name => $entry) {
            if (isset($entry['op_array']) && is_array($entry['op_array'])) {
                runtime_write_op_array_text($lines, 'function ' . $name, $entry['op_array']);
            }
        }
    }

    if (isset($rawDump['class_table']) && is_array($rawDump['class_table'])) {
        foreach ($rawDump['class_table'] as $className => $classEntry) {
            if (!isset($classEntry['function_table']) || !is_array($classEntry['function_table'])) {
                continue;
            }
            foreach ($classEntry['function_table'] as $methodName => $methodEntry) {
                if (isset($methodEntry['op_array']) && is_array($methodEntry['op_array'])) {
                    runtime_write_op_array_text($lines, 'method ' . $className . '::' . $methodName, $methodEntry['op_array']);
                }
            }
        }
    }

    return implode(PHP_EOL, $lines);
}

function runtime_entry_op_array(array $entry)
{
    if (isset($entry['op_array']) && is_array($entry['op_array'])) {
        return $entry['op_array'];
    }
    if (isset($entry['op_arra']) && is_array($entry['op_arra'])) {
        return $entry['op_arra'];
    }
    return null;
}

function extract_runtime_op_arrays(array $rawDump)
{
    $out = array(
        'filename' => isset($rawDump['filename']) ? $rawDump['filename'] : null,
        'op_array' => isset($rawDump['op_array']) ? $rawDump['op_array'] : array(),
        'function_table' => array(),
        'class_table' => array(),
    );

    foreach (array('function_table', 'function_tabl') as $tableKey) {
        if (!isset($rawDump[$tableKey]) || !is_array($rawDump[$tableKey])) {
            continue;
        }
        foreach ($rawDump[$tableKey] as $name => $entry) {
            if (is_array($entry)) {
                $opArray = runtime_entry_op_array($entry);
                if ($opArray !== null) {
                    $out['function_table'][$name] = array('op_array' => $opArray);
                }
            }
        }
    }

    foreach (array('class_table', 'class_tabl') as $tableKey) {
        if (!isset($rawDump[$tableKey]) || !is_array($rawDump[$tableKey])) {
            continue;
        }
        foreach ($rawDump[$tableKey] as $className => $classEntry) {
            if (!is_array($classEntry)) {
                continue;
            }
            $rawCt = null;
            foreach (array('constants_table', 'constants_tabl') as $ctKey) {
                if (isset($classEntry[$ctKey]) && is_array($classEntry[$ctKey])) {
                    $rawCt = $classEntry[$ctKey]; break;
                }
            }
            $rawIf = null;
            foreach (array('interfaces', 'interface') as $ifKey) {
                if (isset($classEntry[$ifKey]) && is_array($classEntry[$ifKey])) {
                    $rawIf = $classEntry[$ifKey]; break;
                }
            }
            $rawTr = null;
            foreach (array('traits', 'trait') as $trKey) {
                if (isset($classEntry[$trKey]) && is_array($classEntry[$trKey])) {
                    $rawTr = $classEntry[$trKey]; break;
                }
            }
            /* Normalize constant sub-entry keys (valu→value, doc_commen→doc_comment) */
            $normalizedCt = array();
            if ($rawCt !== null) {
                foreach ($rawCt as $constName => $constInfo) {
                    if (!is_array($constInfo)) { $normalizedCt[$constName] = $constInfo; continue; }
                    $entry2 = array();
                    foreach ($constInfo as $k => $v) {
                        $k = ($k === 'valu') ? 'value' : (($k === 'doc_commen') ? 'doc_comment' : $k);
                        $entry2[$k] = $v;
                    }
                    $normalizedCt[$constName] = $entry2;
                }
            }
            $rawPi = null;
            foreach (array('properties_info', 'properties_inf') as $piKey) {
                if (isset($classEntry[$piKey]) && is_array($classEntry[$piKey])) {
                    $rawPi = $classEntry[$piKey]; break;
                }
            }
            $rawDpt = null;
            foreach (array('default_properties_table', 'default_properties_tabl') as $dptKey) {
                if (isset($classEntry[$dptKey]) && is_array($classEntry[$dptKey])) {
                    $rawDpt = $classEntry[$dptKey]; break;
                }
            }
            $rawDsmt = null;
            foreach (array('default_static_members_table', 'default_static_members_tabl') as $dsmtKey) {
                if (isset($classEntry[$dsmtKey]) && is_array($classEntry[$dsmtKey])) {
                    $rawDsmt = $classEntry[$dsmtKey]; break;
                }
            }
            $classOut = array(
                'function_table'               => array(),
                'constants_table'              => $normalizedCt,
                'interfaces'                   => $rawIf  !== null ? array_values($rawIf)  : array(),
                'traits'                       => $rawTr  !== null ? array_values($rawTr)  : array(),
                'properties_info'              => $rawPi  !== null ? $rawPi  : array(),
                'default_properties_table'     => $rawDpt !== null ? $rawDpt : array(),
                'default_static_members_table' => $rawDsmt !== null ? $rawDsmt : array(),
                'ce_flags'                     => isset($classEntry['ce_flags'])  ? $classEntry['ce_flags']  : null,
                'parent'                       => isset($classEntry['parent'])     ? $classEntry['parent']     : null,
                'name'                         => isset($classEntry['name'])       ? $classEntry['name']       : null,
            );
            foreach (array('function_table', 'function_tabl') as $methodTableKey) {
                if (!isset($classEntry[$methodTableKey]) || !is_array($classEntry[$methodTableKey])) {
                    continue;
                }
                foreach ($classEntry[$methodTableKey] as $methodName => $methodEntry) {
                    if (is_array($methodEntry)) {
                        $opArray = runtime_entry_op_array($methodEntry);
                        if ($opArray !== null) {
                            $classOut['function_table'][$methodName] = array('op_array' => $opArray);
                        }
                    }
                }
            }
            if ($classOut['function_table']) {
                $out['class_table'][$className] = $classOut;
            }
        }
    }

    return $out;
}

function runtime_entry_filename(array $entry)
{
    if (isset($entry['op_array']) && is_array($entry['op_array']) && isset($entry['op_array']['filename'])) {
        return $entry['op_array']['filename'];
    }
    if (isset($entry['op_arra']) && is_array($entry['op_arra']) && isset($entry['op_arra']['filename'])) {
        return $entry['op_arra']['filename'];
    }
    return null;
}

function is_ioncube_helper_class($name)
{
    return is_string($name) && $name !== '' && (bool)preg_match('/^[0ijlo]{4,}$/i', $name);
}

function runtime_filename_matches($filename, $resolved)
{
    if (!is_string($filename) || $filename === '') {
        return false;
    }
    if ($filename === '(ionCube-protected)') {
        return true;
    }
    $normalizedFile = normalize_path($filename);
    $normalizedResolved = normalize_path($resolved);
    return $normalizedFile === $normalizedResolved || basename($normalizedFile) === basename($normalizedResolved);
}

function filter_runtime_dump($resolved, array $rawDump)
{
    foreach (array('function_table', 'function_tabl') as $tableKey) {
        if (!isset($rawDump[$tableKey]) || !is_array($rawDump[$tableKey])) {
            continue;
        }
        foreach ($rawDump[$tableKey] as $name => $entry) {
            if (!is_array($entry) || !runtime_filename_matches(runtime_entry_filename($entry), $resolved)) {
                unset($rawDump[$tableKey][$name]);
            }
        }
    }

    foreach (array('class_table', 'class_tabl') as $tableKey) {
        if (!isset($rawDump[$tableKey]) || !is_array($rawDump[$tableKey])) {
            continue;
        }
        foreach ($rawDump[$tableKey] as $name => $entry) {
            $keep = false;
            if (is_array($entry)) {
                if (runtime_filename_matches(runtime_entry_filename($entry), $resolved)) {
                    $keep = true;
                }
                foreach (array('function_table', 'function_tabl') as $methodTableKey) {
                    if (!isset($entry[$methodTableKey]) || !is_array($entry[$methodTableKey])) {
                        continue;
                    }
                    foreach ($entry[$methodTableKey] as $methodName => $methodEntry) {
                        if (is_array($methodEntry) && runtime_filename_matches(runtime_entry_filename($methodEntry), $resolved)) {
                            $keep = true;
                        } else {
                            unset($entry[$methodTableKey][$methodName]);
                        }
                    }
                }
                $rawDump[$tableKey][$name] = $entry;
            }
            if (!$keep) {
                unset($rawDump[$tableKey][$name]);
            }
        }
    }

    return $rawDump;
}

function force_runtime_reflection_materialization()
{
    foreach (get_declared_classes() as $className) {
        try {
            $ref = new ReflectionClass($className);
            $ref->getMethods();
            $ref->getProperties();
            $ref->getConstants();
        } catch (Exception $e) {
        }
    }
}

function force_runtime_ioncube_helpers()
{
    if (getenv('OPCODEDUMP_CLASS_DEBUG')) {
        file_put_contents(__DIR__ . DIRECTORY_SEPARATOR . '_class_debug.txt',
            'helper class_exists=' . (class_exists('str_lib', false) ? 'yes' : 'no') .
            ' method_exists=' . (method_exists('str_lib', 'str_lib_conv') ? 'yes' : 'no') . PHP_EOL,
            FILE_APPEND);
    }
    if (class_exists('str_lib', false) && method_exists('str_lib', 'str_lib_conv')) {
        ob_start();
        try {
            $ref = new ReflectionMethod('str_lib', 'str_lib_conv');
            if ($ref->getNumberOfRequiredParameters() === 0) {
                $obj = new str_lib();
                $obj->str_lib_conv();
            }
        } catch (Exception $e) {
        } catch (Throwable $e) {
        }
        ob_end_clean();
    }
}

function runtime_trace_stage($resolved, $stage)
{
    if (!getenv('OPCODEDUMP_TRACE_STAGES')) {
        return;
    }
    file_put_contents(dirname($resolved) . DIRECTORY_SEPARATOR . '_runtime_trace.txt', $stage . PHP_EOL, FILE_APPEND);
}

/* Probe real ionCube property default values via Reflection.
   ionCube stores a placeholder in default_properties_table at load time.
   If ionCube sets a custom create_object handler, newInstanceWithoutConstructor()
   triggers it and the live object's properties_table gets the real decrypted values.
   Returns [ className => [ shortPropName => realValue ] ] for any class where
   Reflection yields a value that differs from the raw dump's default. */
function probe_property_defaults_via_reflection() {
    $probed = array();
    foreach (get_declared_classes() as $cls) {
        try {
            $rc = new ReflectionClass($cls);
            if (!$rc->isUserDefined() || $rc->isAbstract() || $rc->isInterface() || $rc->isTrait()) continue;
            $obj = $rc->newInstanceWithoutConstructor();
            foreach ($rc->getProperties(ReflectionProperty::IS_PUBLIC | ReflectionProperty::IS_PROTECTED | ReflectionProperty::IS_PRIVATE) as $rp) {
                if ($rp->isStatic()) continue;
                $rp->setAccessible(true);
                try {
                    $probed[$cls][$rp->getName()] = $rp->getValue($obj);
                } catch (Exception $e) { /* uninitialized */ }
            }
            unset($obj);
        } catch (Exception $e) { /* skip */ }
    }
    return $probed;
}

/* Patch rawDump's class_table with probed property values.
   Overwrites default_properties_table slots and properties_info.default_value
   for any property where the probed live value differs from the stored placeholder. */
function patch_rawdump_property_defaults(array $rawDump, array $probed) {
    if (empty($probed)) return $rawDump;

    foreach (array('class_table', 'class_tabl') as $tKey) {
        if (!isset($rawDump[$tKey]) || !is_array($rawDump[$tKey])) continue;

        foreach ($rawDump[$tKey] as $cls => $ce) {
            if (!is_array($ce) || !isset($probed[$cls])) continue;
            $classProbed = $probed[$cls];

            // Patch properties_info.default_value
            foreach (array('properties_info', 'properties_inf') as $piKey) {
                if (!isset($rawDump[$tKey][$cls][$piKey]) || !is_array($rawDump[$tKey][$cls][$piKey])) continue;
                foreach ($rawDump[$tKey][$cls][$piKey] as $propKey => $propInfo) {
                    if (!is_array($propInfo)) continue;
                    // propKey is like "ControllerModuleSimplelijoo" — strip class name prefix
                    $shortName = (strpos($propKey, $cls) === 0) ? substr($propKey, strlen($cls)) : $propKey;
                    $shortName = ltrim($shortName, ':');
                    if (!array_key_exists($shortName, $classProbed)) continue;
                    $newVal = $classProbed[$shortName];
                    foreach (array('default_value', 'default_valu') as $dvKey) {
                        if (array_key_exists($dvKey, $rawDump[$tKey][$cls][$piKey][$propKey])) {
                            $rawDump[$tKey][$cls][$piKey][$propKey][$dvKey] = $newVal;
                            break;
                        }
                    }
                }
                break;
            }

            // Patch default_properties_table by positional index (sorted by offset)
            foreach (array('default_properties_table', 'default_properties_tabl') as $dptKey) {
                if (!isset($rawDump[$tKey][$cls][$dptKey]) || !is_array($rawDump[$tKey][$cls][$dptKey])) continue;

                // Build sorted instance prop list (same logic as add_ir_class_entry)
                $instOffsets = array();
                foreach (array('properties_info', 'properties_inf') as $piKey2) {
                    if (!isset($rawDump[$tKey][$cls][$piKey2])) continue;
                    foreach ($rawDump[$tKey][$cls][$piKey2] as $propKey => $propInfo) {
                        if (!is_array($propInfo)) continue;
                        $isStatic = !empty($propInfo['is_static']) || !empty($propInfo['is_stati']);
                        if ($isStatic) continue;
                        $offset = isset($propInfo['offset']) ? (int)$propInfo['offset'] : 0;
                        $shortName = (strpos($propKey, $cls) === 0) ? substr($propKey, strlen($cls)) : $propKey;
                        $shortName = ltrim($shortName, ':');
                        $instOffsets[$shortName] = $offset;
                    }
                    break;
                }
                asort($instOffsets);

                $idx = 0;
                foreach ($instOffsets as $shortName => $offset) {
                    if (array_key_exists($shortName, $classProbed) && array_key_exists($idx, $rawDump[$tKey][$cls][$dptKey])) {
                        $rawDump[$tKey][$cls][$dptKey][$idx] = $classProbed[$shortName];
                    }
                    $idx++;
                }
                break;
            }
        }
        break;
    }
    return $rawDump;
}

function register_stub_autoload()
{
    spl_autoload_register(function ($className) {
        if (!is_string($className) || !preg_match('/\A[A-Za-z_\\\\][A-Za-z0-9_\\\\]*\z/', $className)) {
            return;
        }
        if (strcasecmp(ltrim($className, '\\'), 'str_lib') === 0) {
            return;
        }
        if (class_exists($className, false) || interface_exists($className, false) || trait_exists($className, false)) {
            return;
        }
        $parts = explode('\\', ltrim($className, '\\'));
        $shortName = array_pop($parts);
        if ($parts) {
            eval('namespace ' . implode('\\', $parts) . '; class ' . $shortName . ' {}');
        } else {
            eval('class ' . $shortName . ' {}');
        }
    }, true, true);
}

$scriptDir = __DIR__;
$targets = array_slice($argv, 1);

if (getenv('OPCODEDUMP_PREPEND_CAPTURE')) {
    $primary = isset($_SERVER['SCRIPT_FILENAME']) ? $_SERVER['SCRIPT_FILENAME'] : null;
    if ($primary) {
        putenv('OPCODEDUMP_CAPTURE_FILE=' . $primary);
        register_stub_autoload();
        register_shutdown_function(function () use ($primary) {
            $rawDump = function_exists('dasm_current') ? dasm_current() : dasm_runtime($primary);
            if (!isset($rawDump['filename'])) {
                $rawDump['filename'] = $primary;
            }
            if (getenv('OPCODEDUMP_CAPTURE_DEBUG')) {
                $mainOps = isset($rawDump['op_array']['opcodes']) && is_array($rawDump['op_array']['opcodes']) ? count($rawDump['op_array']['opcodes']) : 0;
                $line = 'compile_capture=' . (isset($rawDump['compile_captur']) ? (int)$rawDump['compile_captur'] : -1)
                    . ' compile_hook_seen=' . (isset($rawDump['compile_hook_see']) ? $rawDump['compile_hook_see'] : -1)
                    . ' compile_hook_matched=' . (isset($rawDump['compile_hook_matche']) ? $rawDump['compile_hook_matche'] : -1)
                    . ' compile_hook_captured=' . (isset($rawDump['compile_hook_capture']) ? $rawDump['compile_hook_capture'] : -1)
                    . ' execute_hook_seen=' . (isset($rawDump['execute_hook_see']) ? $rawDump['execute_hook_see'] : -1)
                    . ' execute_hook_matched=' . (isset($rawDump['execute_hook_matche']) ? $rawDump['execute_hook_matche'] : -1)
                    . ' execute_hook_captured=' . (isset($rawDump['execute_hook_capture']) ? $rawDump['execute_hook_capture'] : -1)
                    . ' last_before=' . (isset($rawDump['compile_hook_last_befor']) ? $rawDump['compile_hook_last_befor'] : '')
                    . ' last_after=' . (isset($rawDump['compile_hook_last_afte']) ? $rawDump['compile_hook_last_afte'] : '')
                    . ' last_oa=' . (isset($rawDump['compile_hook_last_op_arra']) ? $rawDump['compile_hook_last_op_arra'] : '')
                    . ' main_ops=' . $mainOps
                    . ' efree_hook_installed=' . (isset($rawDump['efree_hook_installed']) ? $rawDump['efree_hook_installed'] : -1)
                    . ' efree_hook_calls=' . (isset($rawDump['efree_hook_calls']) ? $rawDump['efree_hook_calls'] : -1)
                    . ' efree_canary_found=' . (isset($rawDump['efree_canary_found']) ? $rawDump['efree_canary_found'] : -1)
                    . ' efree_step1_called=' . (isset($rawDump['efree_step1_called']) ? $rawDump['efree_step1_called'] : -1)
                    . ' efree_replace_done=' . (isset($rawDump['efree_replace_done']) ? $rawDump['efree_replace_done'] : -1)
                    . ' efree_class_count=' . (isset($rawDump['efree_class_count']) ? $rawDump['efree_class_count'] : -1)
                    . ' efree_entries_ptr=0x' . (isset($rawDump['efree_entries_ptr']) ? dechex($rawDump['efree_entries_ptr']) : '0')
                    . "\n";
                file_put_contents(dirname($primary) . DIRECTORY_SEPARATOR . '_capture_debug.txt', $line);
            }
            write_runtime_dump_outputs($primary, $rawDump);
        });
    }
    return;
}

if (!$targets) {
    $targets = array(
        $scriptDir . DIRECTORY_SEPARATOR . 'demo.php',
    );
}

$exitCode = 0;

if (getenv('OPCODEDUMP_RUNTIME_CAPTURE')) {
    $target = isset($targets[0]) ? $targets[0] : null;
    $resolved = $target !== null ? resolve_target($target, $scriptDir) : false;
    if ($resolved === false) {
        fwrite(STDERR, "Cannot find file: {$target}\n");
        exit(1);
    }
    putenv('OPCODEDUMP_CAPTURE_FILE=' . $resolved);

    register_stub_autoload();

    register_shutdown_function(function () use ($resolved, &$exitCode) {
        runtime_trace_stage($resolved, 'shutdown:start');
        force_runtime_ioncube_helpers();
        runtime_trace_stage($resolved, 'shutdown:after_helpers');
        $probedDefaults = probe_property_defaults_via_reflection();
        $rawDump = function_exists('dasm_current') ? dasm_current() : dasm_runtime($resolved);
        $rawDump = patch_rawdump_property_defaults($rawDump, $probedDefaults);
        runtime_trace_stage($resolved, 'shutdown:after_dasm');
        if (!isset($rawDump['filename'])) {
            $rawDump['filename'] = $resolved;
        }
        if (getenv('OPCODEDUMP_CAPTURE_DEBUG')) {
            $mainOps = isset($rawDump['op_array']['opcodes']) && is_array($rawDump['op_array']['opcodes']) ? count($rawDump['op_array']['opcodes']) : 0;
            $line = 'compile_capture=' . (isset($rawDump['compile_capture']) ? (int)$rawDump['compile_capture'] : -1)
                . ' compile_hook_seen=' . (isset($rawDump['compile_hook_seen']) ? $rawDump['compile_hook_seen'] : -1)
                . ' compile_hook_matched=' . (isset($rawDump['compile_hook_matched']) ? $rawDump['compile_hook_matched'] : -1)
                . ' compile_hook_captured=' . (isset($rawDump['compile_hook_captured']) ? $rawDump['compile_hook_captured'] : -1)
                . ' execute_hook_seen=' . (isset($rawDump['execute_hook_seen']) ? $rawDump['execute_hook_seen'] : -1)
                . ' execute_hook_matched=' . (isset($rawDump['execute_hook_matched']) ? $rawDump['execute_hook_matched'] : -1)
                . ' execute_hook_captured=' . (isset($rawDump['execute_hook_captured']) ? $rawDump['execute_hook_captured'] : -1)
                . ' main_ops=' . $mainOps
                . ' efree_hook_installed=' . (isset($rawDump['efree_hook_installed']) ? $rawDump['efree_hook_installed'] : -1)
                . ' efree_hook_calls=' . (isset($rawDump['efree_hook_calls']) ? $rawDump['efree_hook_calls'] : -1)
                . ' efree_canary_found=' . (isset($rawDump['efree_canary_found']) ? $rawDump['efree_canary_found'] : -1)
                . ' efree_step1_called=' . (isset($rawDump['efree_step1_called']) ? $rawDump['efree_step1_called'] : -1)
                . ' efree_replace_done=' . (isset($rawDump['efree_replace_done']) ? $rawDump['efree_replace_done'] : -1)
                . ' efree_class_count=' . (isset($rawDump['efree_class_count']) ? $rawDump['efree_class_count'] : -1)
                . ' efree_entries_ptr=0x' . (isset($rawDump['efree_entries_ptr']) ? dechex($rawDump['efree_entries_ptr']) : '0')
                . "\n";
            file_put_contents(dirname($resolved) . DIRECTORY_SEPARATOR . '_capture_debug.txt', $line);
        }
        runtime_trace_stage($resolved, 'shutdown:before_write');
        if (!write_runtime_dump_outputs($resolved, $rawDump)) {
            $exitCode = 1;
        }
        runtime_trace_stage($resolved, 'shutdown:after_write');
    });

    runtime_trace_stage($resolved, 'require:before');
    require $resolved;
    runtime_trace_stage($resolved, 'require:after');
    exit($exitCode);
}

foreach ($targets as $target) {
    $resolved = resolve_target($target, $scriptDir);
    if ($resolved === false) {
        fwrite(STDERR, "Cannot find file: {$target}\n");
        $exitCode = 1;
        continue;
    }

    $rawDump = dasm_file($resolved);
    if (!write_dump_outputs($resolved, $rawDump)) {
        $exitCode = 1;
        continue;
    }
}

exit($exitCode);
