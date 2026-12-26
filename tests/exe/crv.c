/* The C side of tests/exe/crv.sv. */

#include "crv.h"

#include <string.h>

static uint64_t next_random(void* state) {
    uint64_t* x = state;
    *x ^= *x << 13;
    *x ^= *x >> 7;
    *x ^= *x << 17;
    return *x;
}

/* 0, or the number of the check that failed. */
static int check(struct crv_solver* solver, uint32_t model) {
    uint64_t               seed    = 1;
    const uint8_t          enabled = 1;
    const struct crv_value random  = { CRV_VALUE_KIND_RANDOM, 0 };
    struct crv_result      result;
    struct crv_part        part = { model, &random, 1, &enabled, 1, NULL, 0 };
    crv_solver_solve(solver, &part, 1, next_random, &seed, &result);
    if (result.status != CRV_STATUS_SOLVED || result.values[0] >= 4) {
        return 2;
    }
    /* No values where the model has one: the library panics, and the unwinder has to
       bring the panic back to the call. */
    part.value_count = 0;
    crv_solver_solve(solver, &part, 1, next_random, &seed, &result);
    if (result.status != CRV_STATUS_INTERNAL_ERROR) {
        return 3;
    }
    const char* message = crv_solver_error(solver);
    return message != NULL && strstr(message, "wrong number of values") != NULL ? 0 : 4;
}

/* x < 4, with x of 8 bits. */
int c_crv_check(void) {
    struct crv_builder*       builder = crv_builder_new();
    const struct crv_variable x       = crv_builder_variable(builder, 8);
    const struct crv_expr     four    = crv_builder_constant(builder, 8, 4);
    const uint32_t            block   = crv_builder_block(builder);
    crv_builder_constraint(builder, block, crv_builder_binary(builder, CRV_BINARY_LESS, x.expr, four));
    struct crv_bytes   model  = { NULL, 0 };
    const bool         made   = crv_builder_finish(builder, &model);
    struct crv_solver* solver = crv_solver_new();
    uint32_t           id     = 0;
    const bool         added  = made && crv_solver_add(solver, model.data, model.length, &id);
    crv_bytes_free(model);
    crv_builder_free(builder);
    const int failed = added ? check(solver, id) : 1;
    crv_solver_free(solver);
    return failed;
}
