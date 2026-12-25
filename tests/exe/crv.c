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
static int check(CrvSolver* solver) {
    uint64_t        seed    = 1;
    const uint8_t   enabled = 1;
    const CrvValue  random  = { CRV_VALUE_KIND_RANDOM, 0 };
    CrvResult       result;
    crv_solver_solve(solver, &random, 1, &enabled, 1, next_random, &seed, &result);
    if (result.status != CRV_STATUS_SOLVED || result.values[0] >= 4) {
        return 2;
    }
    /* No values where the model has one: the library panics, and the unwinder has to
       bring the panic back to the call. */
    crv_solver_solve(solver, &random, 0, &enabled, 1, next_random, &seed, &result);
    if (result.status != CRV_STATUS_INTERNAL_ERROR) {
        return 3;
    }
    const char* message = crv_solver_error(solver);
    return message != NULL && strstr(message, "wrong number of values") != NULL ? 0 : 4;
}

/* x < 4, with x of 8 bits. */
int c_crv_check(void) {
    CrvBuilder*       builder = crv_builder_new();
    const CrvVariable x       = crv_builder_variable(builder, 8);
    const CrvExpr     four    = crv_builder_constant(builder, 8, 4);
    const uint32_t    block   = crv_builder_block(builder);
    crv_builder_constraint(builder, block, crv_builder_binary(builder, CRV_BINARY_LESS, x.expr, four));
    CrvBytes   model  = { NULL, 0 };
    const bool made   = crv_builder_finish(builder, &model);
    CrvSolver* solver = made ? crv_solver_new(model.data, model.length) : NULL;
    crv_bytes_free(model);
    crv_builder_free(builder);
    const int failed = solver == NULL ? 1 : check(solver);
    crv_solver_free(solver);
    return failed;
}
