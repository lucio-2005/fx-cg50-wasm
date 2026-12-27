/* wasm: run WebAssembly programs from Python with the wasm3 interpreter.

   Everything that wasm3 allocates is on the Python heap, in a list that starts
   in the Instance object. The GC therefore keeps it for as long as the instance
   is reachable and then frees it. This doesn't need a finaliser, which
   PythonExtra+ doesn't enable. Blocks are linked by their start address because
   the GC ignores pointers to the inside of a block. */

#include "py/dynruntime.h"
#include <alloca.h>
#include <string.h>

#include "src/wasm3_port.h"
#include "src/wasm3/wasm3.h"
#include "src/wasm3/m3_env.h"

/* wasm3 redefines these as operators */
#undef and
#undef or
#undef not

typedef struct block {
    struct block *next, *prev;
    /* Keep the payload 8-aligned */
} block_t;

typedef struct {
    mp_obj_base_t base;
    /* All of wasm3's allocations for this instance */
    block_t *blocks;
    /* These must stay reachable: wasm3 has pointers into them */
    mp_obj_t code;
    mp_obj_t imports;
    /* Exception raised by an imported function, to raise again once wasm3 has
       returned */
    mp_obj_t exception;

    IM3Runtime runtime;
    IM3Module module;
} wasm_instance_t;

/* Set up in mpy_init(). The GC doesn't look for objects here, but it finds
   _poll in the module's globals, and the types are in the add-in. */
static mp_obj_full_type_t wasm_instance_type;
static mp_obj_t poll_fun;
static const mp_obj_type_t *type_bytes, *type_dict;
static char *stack_base;

/* mp_raise_msg_varg() isn't available in native modules */
static NORETURN void raise_fmt(qstr type, char const *fmt, size_t n,
    mp_obj_t const *args)
{
    mp_obj_t msg = mp_binary_op(MP_BINARY_OP_MODULO,
        mp_obj_new_str(fmt, strlen(fmt)), mp_obj_new_tuple(n, args));
    nlr_raise(mp_call_function_n_kw(mp_load_global(type), 1, 0, &msg));
    __builtin_unreachable();
}
static mp_obj_t new_str(char const *str)
{
    return mp_obj_new_str(str, strlen(str));
}

/* Exceptions are based on setjmp(), which has to be called from the function
   that catches them, and by its real name so that GCC knows about its special
   behavior. This jumps to the add-in's setjmp() without using the stack. */
void *addin_setjmp;
__asm__(
    ".text\n"
    ".align 2\n"
    ".globl _setjmp\n"
"_setjmp:\n"
    "mov.l  1f, r1\n"
    "mov.l  @r1, r1\n"
    "jmp    @r1\n"
    "nop\n"
    ".align 2\n"
"1:  .long  _addin_setjmp\n");
#define TRY(nlr) \
    ((mp_fun_table.nlr_push)(&(nlr)), setjmp((nlr).jmpbuf) == 0)
#define END_TRY() mp_fun_table.nlr_pop()

//=== Allocator ===//

/* Instance on whose behalf wasm3 is currently running */
static wasm_instance_t *owner = NULL;

void *pe_wasm_calloc(size_t count, size_t size)
{
    size_t total;
    if(__builtin_mul_overflow(count, size, &total) ||
       __builtin_add_overflow(total, sizeof(block_t), &total))
        return NULL;

    block_t *b = m_malloc(total); /* doesn't raise in native modules */
    if(!b)
        return NULL;
    memset(b, 0, total);

    b->next = owner->blocks;
    if(b->next)
        b->next->prev = b;
    owner->blocks = b;
    return b + 1;
}

void *pe_wasm_realloc(void *ptr, size_t size)
{
    if(!ptr)
        return pe_wasm_calloc(1, size);
    if(size > SIZE_MAX - sizeof(block_t))
        return NULL;

    block_t *old = (block_t *)ptr - 1;
    block_t *b = m_realloc(old, size + sizeof(block_t));
    if(!b)
        return NULL;

    if(b->next)
        b->next->prev = b;
    if(b->prev)
        b->prev->next = b;
    else
        owner->blocks = b;
    return b + 1;
}

void pe_wasm_free(void *ptr)
{
    if(!ptr)
        return;

    block_t *b = (block_t *)ptr - 1;
    if(b->next)
        b->next->prev = b->prev;
    if(b->prev)
        b->prev->next = b->next;
    else
        owner->blocks = b->next;
    m_free(b);
}

//=== C stack ===//

/* C stack needed to load an instance and to call a function (in either
   direction), with some margin for interrupts */
#define STACK_LOAD 5120
#define STACK_CALL 4096
#define STACK_POLL 1536

/* gint has 16 kB of stack at the end of the 512 kB of user RAM. Modules can't
   access gint_stack_top, so work it out from an address in the stack. */
static void find_stack_base(void)
{
    uint32_t sp = (uint32_t)__builtin_frame_address(0);
    uint32_t base = (sp | 0x7ffff) + 1 - 0x4000;
    /* If this isn't gint's stack, assume that we have 10 kB left */
    if(sp <= base || (sp >> 19) != (0x08100000 >> 19))
        base = sp - 10240;
    stack_base = (char *)base;
}

void *pe_wasm_stack_base(void)
{
    return stack_base;
}

static bool has_stack(int needed)
{
    return (char *)__builtin_frame_address(0) - stack_base >= needed;
}

static void check_stack(int needed)
{
    if(!has_stack(needed))
        mp_raise_msg(&mp_type_RuntimeError,
            MP_ERROR_TEXT("wasm: not enough stack"));
}

//=== Interrupts and errors ===//

/* Raise KeyboardInterrupt if AC/ON was pressed. Modules can't see that, but
   Python code checks it whenever it loops, so call a function that does just
   that. wasm3 calls this once every 1024 function calls and loop iterations
   (see wasm3_port.h). */
int yield_countdown;

M3Result m3_YieldSlow(void)
{
    yield_countdown = 1024;
    if(!has_stack(STACK_POLL))
        return m3Err_none;

    wasm_instance_t *self = owner;
    nlr_buf_t nlr;
    if(TRY(nlr)) {
        mp_call_function_n_kw(poll_fun, 0, 0, NULL);
        END_TRY();
        return m3Err_none;
    }
    self->exception = MP_OBJ_FROM_PTR(nlr.ret_val);
    return m3Err_trapAbort;
}

static NORETURN void raise_error(M3Result err)
{
    if(err == m3Err_mallocFailed || err == m3Err_mallocFailedCodePage)
        nlr_raise(mp_load_global(MP_QSTR_MemoryError));
    mp_obj_t arg = new_str(err);
    raise_fmt(MP_QSTR_RuntimeError, "wasm: %s", 1, &arg);
}

/* Leave wasm3: restore the owner, then raise whatever stopped the code. */
static void leave(wasm_instance_t *self, wasm_instance_t *prev, M3Result err)
{
    owner = prev;
    if(!err)
        return;

    if(self->exception != MP_OBJ_NULL) {
        mp_obj_t exc = self->exception;
        self->exception = MP_OBJ_NULL;
        nlr_raise(exc);
    }
    raise_error(err);
}

//=== Conversions ===//

static uint64_t get_i64(mp_obj_t obj)
{
    if(mp_obj_is_small_int(obj))
        return (int64_t)MP_OBJ_SMALL_INT_VALUE(obj);

    /* This raises TypeError for anything but integers */
    uint32_t low = mp_obj_get_int_truncated(obj);
    uint32_t high = mp_obj_get_int_truncated(
        mp_binary_op(MP_BINARY_OP_RSHIFT, obj, MP_OBJ_NEW_SMALL_INT(32)));
    return ((uint64_t)high << 32) | low;
}

static mp_obj_t new_i64(int64_t v)
{
    if(v == (int32_t)v)
        return mp_obj_new_int((int32_t)v);
    mp_obj_t high = mp_binary_op(MP_BINARY_OP_LSHIFT,
        mp_obj_new_int((int32_t)(v >> 32)), MP_OBJ_NEW_SMALL_INT(32));
    return mp_binary_op(MP_BINARY_OP_OR, high,
        mp_obj_new_int_from_uint((uint32_t)v));
}

/* Integers wrap around, like in C. `slot` is one 8-byte wasm3 stack slot. */
static void obj_to_slot(mp_obj_t obj, M3ValueType type, void *slot)
{
    switch(type) {
    case c_m3Type_i32: *(uint32_t *)slot = get_i64(obj); break;
    case c_m3Type_i64: *(uint64_t *)slot = get_i64(obj); break;
    case c_m3Type_f32: *(float *)slot = mp_obj_get_float(obj); break;
    case c_m3Type_f64: *(double *)slot = mp_obj_get_float(obj); break;
    default: mp_raise_TypeError(MP_ERROR_TEXT("wasm: unsupported type"));
    }
}

static mp_obj_t slot_to_obj(void const *slot, M3ValueType type)
{
    switch(type) {
    case c_m3Type_i32: return mp_obj_new_int(*(int32_t *)slot);
    case c_m3Type_i64: return new_i64(*(int64_t *)slot);
    case c_m3Type_f32: return mp_obj_new_float_from_f(*(float *)slot);
    case c_m3Type_f64: return mp_obj_new_float(*(double *)slot);
    default: mp_raise_TypeError(MP_ERROR_TEXT("wasm: unsupported type"));
    }
}

//=== Imported functions ===//

/* Called by wasm3 when the code calls an import. The stack has one slot per
   return value, then one per argument. We can't raise through wasm3. */
static void const *call_import(IM3Runtime runtime, IM3ImportContext ctx,
    uint64_t *sp, void *mem)
{
    (void)mem;
    wasm_instance_t *self = m3_GetUserData(runtime);
    wasm_instance_t *prev = owner;

    nlr_buf_t nlr;
    if(TRY(nlr)) {
        check_stack(STACK_CALL);
        IM3Function f = ctx->function;
        int nret = m3_GetRetCount(f), narg = m3_GetArgCount(f);

        mp_obj_t *args = alloca(narg * sizeof *args + 1);
        for(int i = 0; i < narg; i++)
            args[i] = slot_to_obj(sp + nret + i, m3_GetArgType(f, i));

        mp_obj_t ret = mp_call_function_n_kw(
            MP_OBJ_FROM_PTR(ctx->userdata), narg, 0, args);

        if(nret == 1)
            obj_to_slot(ret, m3_GetRetType(f, 0), sp);
        else if(nret > 1) {
            mp_obj_t *items;
            size_t len;
            mp_obj_get_array(ret, &len, &items);
            if(len != (size_t)nret)
                mp_raise_ValueError(MP_ERROR_TEXT("wasm: wrong result count"));
            for(int i = 0; i < nret; i++)
                obj_to_slot(items[i], m3_GetRetType(f, i), sp + i);
        }
        END_TRY();
        owner = prev;
        return m3Err_none;
    }

    owner = prev;
    self->exception = MP_OBJ_FROM_PTR(nlr.ret_val);
    return m3Err_trapAbort;
}

/* Find imports[module][name], or MP_OBJ_NULL. */
static mp_obj_t find_import(mp_obj_t imports, M3ImportInfo const *info)
{
    char const *path[2] = { info->moduleUtf8, info->fieldUtf8 };
    mp_obj_t o = imports;

    for(int i = 0; i < 2; i++) {
        if(mp_obj_get_type(o) != type_dict)
            return MP_OBJ_NULL;
        mp_obj_t get[3];
        mp_load_method(o, MP_QSTR_get, get);
        get[2] = new_str(path[i]);
        o = mp_fun_table.call_method_n_kw(1, 0, get);
    }
    return o;
}

static bool is_callable(mp_obj_t o)
{
    return mp_obj_is_true(mp_call_function_n_kw(
        mp_load_global(MP_QSTR_callable), 1, 0, &o));
}

static char type_char(M3ValueType type)
{
    return type == c_m3Type_i32 ? 'i' : type == c_m3Type_i64 ? 'I' :
           type == c_m3Type_f32 ? 'f' : type == c_m3Type_f64 ? 'F' : 0;
}

static void link_imports(wasm_instance_t *self)
{
    for(uint32_t i = 0; i < self->module->numFunctions; i++) {
        IM3Function f = &self->module->functions[i];
        if(!f->import.moduleUtf8 || !f->import.fieldUtf8)
            continue;

        mp_obj_t fun = find_import(self->imports, &f->import);
        if(fun == MP_OBJ_NULL || !is_callable(fun)) {
            mp_obj_t names[2] = { new_str(f->import.moduleUtf8),
                new_str(f->import.fieldUtf8) };
            raise_fmt(MP_QSTR_ImportError, "wasm: no function '%s.%s'", 2,
                names);
        }

        /* Signature in wasm3's notation: returns(arguments) */
        int nret = m3_GetRetCount(f), narg = m3_GetArgCount(f), n = 0;
        char sig[32 + 4];
        if(nret + narg > 32)
            mp_raise_TypeError(MP_ERROR_TEXT("wasm: too many arguments"));
        for(int j = 0; j < nret; j++)
            sig[n++] = type_char(m3_GetRetType(f, j));
        if(!nret)
            sig[n++] = 'v';
        sig[n++] = '(';
        for(int j = 0; j < narg; j++)
            sig[n++] = type_char(m3_GetArgType(f, j));
        sig[n++] = ')';
        sig[n] = 0;
        if(strlen(sig) != (size_t)n)
            mp_raise_TypeError(MP_ERROR_TEXT("wasm: unsupported type"));

        M3Result err = m3_LinkRawFunctionEx(self->module, f->import.moduleUtf8,
            f->import.fieldUtf8, sig, call_import, MP_OBJ_TO_PTR(fun));
        if(err)
            raise_error(err);
    }
}

//=== Instance objects ===//

static void instance_init(wasm_instance_t *self, int stack_size)
{
    mp_buffer_info_t buf;
    mp_get_buffer_raise(self->code, &buf, MP_BUFFER_READ);

    IM3Environment env = m3_NewEnvironment();
    if(!env)
        raise_error(m3Err_mallocFailed);
    self->runtime = m3_NewRuntime(env, stack_size, self);
    if(!self->runtime)
        raise_error(m3Err_mallocFailed);

    M3Result err = m3_ParseModule(env, &self->module, buf.buf, buf.len);
    if(err)
        raise_error(err);
    err = m3_LoadModule(self->runtime, self->module);
    if(err)
        raise_error(err);
    link_imports(self);
    err = m3_RunStart(self->module);
    leave(self, owner, err);
}

/* Instance(code, imports=None, stack=4096) */
static mp_obj_t instance_make_new(const mp_obj_type_t *type, size_t n_args,
    size_t n_kw, const mp_obj_t *all_args)
{
    check_stack(STACK_LOAD);

    enum { ARG_code, ARG_imports, ARG_stack };
    const mp_arg_t allowed[] = {
        { MP_QSTR_code, MP_ARG_REQUIRED | MP_ARG_OBJ, {0} },
        { MP_QSTR_imports, MP_ARG_OBJ, {.u_obj = mp_const_none} },
        { MP_QSTR_stack, MP_ARG_INT, {.u_int = 4096} },
    };
    mp_arg_val_t args[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all_kw_array(n_args, n_kw, all_args, MP_ARRAY_SIZE(allowed),
        allowed, args);
    if(args[ARG_stack].u_int < 256)
        mp_raise_ValueError(MP_ERROR_TEXT("wasm: stack too small"));

    wasm_instance_t *self = mp_obj_malloc(wasm_instance_t, type);
    self->blocks = NULL;
    self->imports = args[ARG_imports].u_obj;
    self->exception = MP_OBJ_NULL;
    self->runtime = NULL;
    self->module = NULL;

    /* wasm3 reads the code lazily, so make sure that it can't change */
    self->code = args[ARG_code].u_obj;
    if(mp_obj_get_type(self->code) != type_bytes) {
        mp_buffer_info_t buf;
        mp_get_buffer_raise(self->code, &buf, MP_BUFFER_READ);
        self->code = mp_obj_new_bytes(buf.buf, buf.len);
    }

    wasm_instance_t *prev = owner;
    owner = self;
    nlr_buf_t nlr;
    if(TRY(nlr)) {
        instance_init(self, args[ARG_stack].u_int);
        END_TRY();
        owner = prev;
    }
    else {
        owner = prev;
        nlr_raise(MP_OBJ_FROM_PTR(nlr.ret_val));
    }
    return MP_OBJ_FROM_PTR(self);
}

/* call(name, *args) */
static mp_obj_t instance_call(size_t n_args, const mp_obj_t *args)
{
    check_stack(STACK_CALL);

    wasm_instance_t *self = MP_OBJ_TO_PTR(args[0]);
    char const *name = mp_obj_str_get_str(args[1]);
    int narg = n_args - 2;

    wasm_instance_t *prev = owner;
    owner = self;

    /* This compiles the function the first time */
    IM3Function f;
    M3Result err = m3_FindFunctionIn(&f, self->module, name);
    if(err == m3Err_functionLookupFailed) {
        owner = prev;
        raise_fmt(MP_QSTR_AttributeError, "wasm: no function '%s'", 1,
            &args[1]);
    }
    leave(self, prev, err);

    int nret = m3_GetRetCount(f);
    if((int)m3_GetArgCount(f) != narg) {
        mp_obj_t info[3] = { args[1], mp_obj_new_int(m3_GetArgCount(f)),
            mp_obj_new_int(narg) };
        raise_fmt(MP_QSTR_TypeError,
            "wasm: %s() takes %d arguments, not %d", 3, info);
    }

    int n = MAX(narg, nret);
    uint64_t *slots = alloca(n * sizeof *slots + 1);
    void const **ptrs = alloca(n * sizeof *ptrs + 1);
    for(int i = 0; i < n; i++)
        ptrs[i] = &slots[i];
    for(int i = 0; i < narg; i++)
        obj_to_slot(args[2 + i], m3_GetArgType(f, i), &slots[i]);

    owner = self;
    err = m3_Call(f, narg, ptrs);
    if(!err)
        err = m3_GetResults(f, nret, ptrs);
    leave(self, prev, err);

    mp_obj_t ret = mp_const_none;
    if(nret == 1)
        ret = slot_to_obj(&slots[0], m3_GetRetType(f, 0));
    else if(nret > 1) {
        mp_obj_t *items = alloca(nret * sizeof *items);
        for(int i = 0; i < nret; i++)
            items[i] = slot_to_obj(&slots[i], m3_GetRetType(f, i));
        ret = mp_obj_new_tuple(nret, items);
    }
    return ret;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR(instance_call_obj, 2, instance_call);

/* Check that [ptr, ptr+len) is in the WASM memory and return its address. The
   result is only valid until WASM code runs again, as the memory can move. */
static uint8_t *get_memory(mp_obj_t self_in, mp_obj_t ptr_in, size_t len)
{
    wasm_instance_t *self = MP_OBJ_TO_PTR(self_in);
    uint32_t ptr = get_i64(ptr_in);
    size_t size;
    uint8_t *mem = m3_GetMemory(self->module, &size, 0);

    if(!mem || ptr > size || len > size - ptr)
        mp_raise_msg(&mp_type_IndexError,
            MP_ERROR_TEXT("wasm: address out of range"));
    return mem + ptr;
}

/* read(ptr, len) -> bytes */
static mp_obj_t instance_read(mp_obj_t self_in, mp_obj_t ptr, mp_obj_t len_in)
{
    int len = mp_obj_get_int(len_in);
    if(len < 0)
        mp_raise_ValueError(MP_ERROR_TEXT("wasm: negative size"));
    return mp_obj_new_bytes(get_memory(self_in, ptr, len), len);
}
static MP_DEFINE_CONST_FUN_OBJ_3(instance_read_obj, instance_read);

/* write(ptr, buffer) */
static mp_obj_t instance_write(mp_obj_t self_in, mp_obj_t ptr, mp_obj_t data)
{
    mp_buffer_info_t buf;
    mp_get_buffer_raise(data, &buf, MP_BUFFER_READ);
    memcpy(get_memory(self_in, ptr, buf.len), buf.buf, buf.len);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(instance_write_obj, instance_write);

/* memsize() -> int */
static mp_obj_t instance_memsize(mp_obj_t self_in)
{
    wasm_instance_t *self = MP_OBJ_TO_PTR(self_in);
    return mp_obj_new_int_from_uint(m3_GetMemorySize(self->module, 0));
}
static MP_DEFINE_CONST_FUN_OBJ_1(instance_memsize_obj, instance_memsize);

static mp_map_elem_t instance_locals_table[4];
static MP_DEFINE_CONST_DICT(instance_locals, instance_locals_table);

//=== Module ===//

mp_obj_t mpy_init(mp_obj_fun_bc_t *self, size_t n_args, size_t n_kw,
    mp_obj_t *args)
{
    MP_DYNRUNTIME_INIT_ENTRY

    find_stack_base();
    addin_setjmp = mp_fun_table.setjmp_;
    type_bytes = &mp_type_bytes;
    type_dict = mp_fun_table.type_dict;

    /* See m3_YieldSlow() */
    mp_obj_t code = new_str("def _poll():\n for _ in(0,):pass\n");
    mp_call_function_n_kw(mp_load_global(MP_QSTR_exec), 1, 0, &code);
    poll_fun = mp_load_global(MP_QSTR__poll);

    mp_map_elem_t *t = instance_locals_table;
    t[0] = (mp_map_elem_t){ MP_OBJ_NEW_QSTR(MP_QSTR_call),
        MP_OBJ_FROM_PTR(&instance_call_obj) };
    t[1] = (mp_map_elem_t){ MP_OBJ_NEW_QSTR(MP_QSTR_read),
        MP_OBJ_FROM_PTR(&instance_read_obj) };
    t[2] = (mp_map_elem_t){ MP_OBJ_NEW_QSTR(MP_QSTR_write),
        MP_OBJ_FROM_PTR(&instance_write_obj) };
    t[3] = (mp_map_elem_t){ MP_OBJ_NEW_QSTR(MP_QSTR_memsize),
        MP_OBJ_FROM_PTR(&instance_memsize_obj) };

    wasm_instance_type.base.type = &mp_type_type;
    wasm_instance_type.flags = MP_TYPE_FLAG_NONE;
    wasm_instance_type.name = MP_QSTR_Instance;
    MP_OBJ_TYPE_SET_SLOT(&wasm_instance_type, make_new, instance_make_new, 0);
    MP_OBJ_TYPE_SET_SLOT(&wasm_instance_type, locals_dict, &instance_locals, 1);
    mp_store_global(MP_QSTR_Instance, MP_OBJ_FROM_PTR(&wasm_instance_type));

    MP_DYNRUNTIME_INIT_EXIT
}
