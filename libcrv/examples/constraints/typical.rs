// SPDX-License-Identifier: MIT

//! The 14 typical problems. Each comment gives the constraints and, after "outside",
//! the values of the testbench's `it`th call.

use crate::build::{M, width};
use crate::{Call, Harness, Problem, problem};

pub(crate) const PROBLEMS: [Problem; 15] = [
    problem("t01", false, t01),
    problem("t02", false, t02),
    problem("t02hard", false, t02_hard),
    problem("t03", false, t03),
    problem("t04", true, t04),
    problem("t05", false, t05),
    problem("t06", true, t06),
    problem("t07", true, t07),
    problem("t08", true, t08),
    problem("t09", true, t09),
    problem("t10", true, t10),
    problem("t11", false, t11),
    problem("t12", true, t12),
    problem("t13", true, t13),
    problem("t14", false, t14),
];

/// A problem of one model, whose outside values `outside` gives.
fn single(harness: &mut Harness, m: M, outside: impl Fn(u64) -> Vec<u64> + 'static) -> Call {
    let model = harness.add(m.finish());
    // Without outside values, the empty `Vec` does not allocate.
    Box::new(move |harness, it| harness.solve(&model, &outside(it)).map(drop))
}

/// UART delays.
///
/// ```systemverilog
/// rand int unsigned dly_to_next_rx_trans, dly_to_next_tx_trans;
/// rand bit en_rx;
/// constraint c_rx { dly_to_next_rx_trans dist {0 :/ 5, [1:100] :/ 5, [100:10000] :/ 2}; }
/// constraint c_tx { dly_to_next_tx_trans dist {0 :/ 5, [1:100] :/ 5, [100:10000] :/ 2}; }
/// constraint c_en { en_rx == 1; }
/// ```
/// Left out: the `dist` weights.
fn t01(harness: &mut Harness) -> Call {
    let mut m = M::new();
    for _ in 0..2 {
        let delay = m.var(32);
        let listed = m.inside(delay, &[0..=0, 1..=100, 100..=10000]);
        m.req(listed);
    }
    let en = m.var(1);
    let one = m.c(1, 1);
    let c = m.eq(en, one);
    m.req(c);
    single(harness, m, |_| Vec::new())
}

/// The widths of an OBI agent configuration.
///
/// ```systemverilog
/// rand bit enabled, cov_model_enabled, trn_log_enabled, ignore_rready,
///          write_enabled, read_enabled, drv_slv_gnt;
/// rand active_e is_active;  rand mode_e drv_mode;   // 1 bit each
/// rand int unsigned auser_width, wuser_width, ruser_width, addr_width, data_width,
///          id_width, achk_width, rchk_width, drv_slv_gnt_fixed_latency,
///          drv_slv_gnt_random_latency_min, drv_slv_gnt_random_latency_max;
/// constraint defaults_cons {
///   soft enabled == 1;  soft is_active == 0;  soft cov_model_enabled == 0;
///   soft trn_log_enabled == 1;  ignore_rready == 1;
///   soft auser_width == 0;  soft wuser_width == 0;  soft ruser_width == 0;
///   soft addr_width == 32;  soft data_width == 32;  soft id_width == 0;
///   soft achk_width == 0;  soft rchk_width == 0;
///   soft write_enabled == 1;  soft read_enabled == 1;  soft drv_mode == 0;
///   soft drv_slv_gnt == 1;  soft drv_slv_gnt_fixed_latency == 1;
///   soft drv_slv_gnt_random_latency_min == 1;
///   soft drv_slv_gnt_random_latency_max == 1;
/// }
/// ```
/// Left out: every `soft` constraint, so `t02` has one constraint. `t02hard` makes
/// them hard instead; they contradict nothing, so its solutions are the ones that
/// 18.5.13 gives.
fn t02(harness: &mut Harness) -> Call {
    obi(harness, false)
}

fn t02_hard(harness: &mut Harness) -> Call {
    obi(harness, true)
}

fn obi(harness: &mut Harness, keep_soft: bool) -> Call {
    let mut m = M::new();
    let ignore_rready = m.var(1);
    let one = m.c(1, 1);
    let c = m.eq(ignore_rready, one);
    m.req(c);
    let soft_bits = [1, 0, 0, 1, 1, 1, 0, 1].map(|value| (1, value));
    let soft_words = [0, 0, 0, 32, 32, 0, 0, 0, 1, 1, 1].map(|value| (32, value));
    for (bits, value) in soft_bits.into_iter().chain(soft_words) {
        let variable = m.var(bits);
        if keep_soft {
            let value = m.c(bits, value);
            let c = m.eq(variable, value);
            m.req(c);
        }
    }
    single(harness, m, |_| Vec::new())
}

/// An EDN configuration.
///
/// ```systemverilog
/// rand int glen_auto_mode;  rand mubi4_t enable, boot_req_mode, auto_req_mode;
/// rand int unsigned num_boot_reqs;
/// constraint c1 { glen_auto_mode dist {1 :/ 50, [2:100] :/ 49, 4095 :/ 1}; }
/// constraint c2 { enable dist {MuBi4True :/ enable_pct, MuBi4False :/ 100 - enable_pct}; }
/// constraint c3 {
///   {boot_req_mode, auto_req_mode} dist {{True, False} :/ boot_pct,
///     {False, True} :/ auto_pct, {False, False} :/ 100 - boot_pct - auto_pct};
///   num_boot_reqs inside {[min_num_boot_reqs:max_num_boot_reqs]};
/// }
/// ```
/// Outside: `enable_pct` changes, but only as a weight; the bounds are 1 and 4.
/// Left out: the `dist` weights, so the run with changing values is the warm one.
fn t03(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let glen = m.var(32);
    let [_, boot, auto] = [(); 3].map(|()| m.var_in(4, &[6..=6, 9..=9]));
    let requests = m.var(32);
    let (low, high) = (m.known(32), m.known(32));
    let c = m.inside(glen, &[1..=100, 4095..=4095]);
    m.req(c);
    let both = m.concat(boot, auto);
    let c = m.inside(both, &[0x69..=0x69, 0x96..=0x96, 0x99..=0x99]);
    m.req(c);
    let c = m.within(requests, low, high);
    m.req(c);
    single(harness, m, |_| vec![1, 4])
}

/// AES message lengths.
///
/// ```systemverilog
/// rand int message_length, aad_length;
/// constraint data_c {
///   message_length inside {[message_len_min:message_len_max]};
///   (message_length % 16) dist {0 :/ 1, [1:$] :/ 2};
/// }
/// constraint aad_c {
///   aad_length inside {[aad_len_min:aad_len_max]};
///   (aad_length % 16) dist {0 :/ 1, [1:$] :/ 2};
/// }
/// ```
/// Outside: `message_len_min = 1`, `message_len_max = 16 + it % 512`,
/// `aad_len_min = 0`, `aad_len_max = 64`.
/// Left out: both `dist`s; the values they list are all that the remainders have.
fn t04(harness: &mut Harness) -> Call {
    let mut m = M::new();
    for _ in 0..2 {
        let length = m.var(32);
        let (low, high) = (m.known(32), m.known(32));
        let c = m.within_signed(length, low, high);
        m.req(c);
    }
    single(harness, m, |it| vec![1, 16 + it % 512, 0, 64])
}

/// A TPM address.
///
/// ```systemverilog
/// rand bit is_hw_reg_offset, is_hw_reg_region, is_valid_locality, is_addr_word_aligned;
/// rand bit [23:0] tpm_addr;
/// constraint tpm_addr_c {
///   solve is_hw_reg_offset, is_hw_reg_region, is_valid_locality,
///         is_addr_word_aligned before tpm_addr;
///   is_hw_reg_offset -> (tpm_addr[11:0] & 12'hffc) inside
///     {12'h0, 12'h8, 12'hC, 12'h10, 12'h10, 12'h18, 12'h28, 12'hF00, 12'hF04};
///   is_hw_reg_region -> tpm_addr inside {[24'hD4_0000:24'hD4_FFFF]};
///   is_valid_locality -> tpm_addr[15:12] < 5;
///   is_addr_word_aligned -> tpm_addr[1:0] == 0;
/// }
/// ```
fn t05(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let flags = m.vars(4, 1);
    let addr = m.var(24);
    m.before(&flags, &[addr]);
    let low = m.bits(addr, 11, 0);
    let mask = m.c(12, 0xffc);
    let masked = m.band(low, mask);
    let offsets = [0, 8, 0xc, 0x10, 0x18, 0x28, 0xf00, 0xf04].map(|o| o..=o);
    let c = m.inside(masked, &offsets);
    m.when(flags[0], |m| m.req(c));
    let c = m.inside(addr, &[0xd4_0000..=0xd4_ffff]);
    m.when(flags[1], |m| m.req(c));
    let locality = m.bits(addr, 15, 12);
    let locality = m.zx(locality, 32);
    let five = m.int(5);
    let c = m.lt(locality, five);
    m.when(flags[2], |m| m.req(c));
    let byte = m.bits(addr, 1, 0);
    let zero = m.c(2, 0);
    let c = m.eq(byte, zero);
    m.when(flags[3], |m| m.req(c));
    single(harness, m, |_| Vec::new())
}

/// A TileLink register access.
///
/// ```systemverilog
/// rand bit [31:0] a_addr, a_data;  rand bit [3:0] a_mask;  rand bit [1:0] a_size;
/// rand bit [2:0] a_opcode;  rand bit [7:0] a_source;  rand int unsigned a_valid_delay;
/// constraint c1 { a_opcode inside {4, 0, 1}; }
/// constraint c2 { a_valid_delay inside {[0:50]}; }
/// constraint c3 { $countones(a_mask ^ {a_mask[2:0], 1'b0}) <= 2; }
/// constraint c4 { a_opcode == 0 -> $countones(a_mask) == (1 << a_size); }
/// constraint c5 { (a_mask & ~(((1 << (1 << a_size)) - 1) << a_addr[1:0])) == 0; }
/// constraint c6 { (a_addr & ((1 << a_size) - 1)) == 0; }
/// constraint c7 { a_size <= 2; }
/// // randomize() with
/// { a_addr[31:2] == local::addr[31:2]; a_addr[1:0] == local::addr[1:0]; }
/// ```
/// Outside: `addr = 32'h4000_0000 + ((it % 64) << 2)`.
fn t06(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let addr = m.var(32);
    let _data = m.var(32);
    let mask = m.var(4);
    let size = m.var(2);
    let opcode = m.var(3);
    let _source = m.var(8);
    let delay = m.var(32);
    let outside = m.known(32);

    let c = m.inside(opcode, &[4..=4, 0..=1]);
    m.req(c);
    let c = m.inside(delay, &[0..=50]);
    m.req(c);
    let low = m.bits(mask, 2, 0);
    let zero = m.c(1, 0);
    let shifted = m.concat(low, zero);
    let changes = m.xor(mask, shifted);
    let changes = m.b.count_ones(changes, width(32));
    let two = m.int(2);
    let c = m.le(changes, two);
    m.req(c);
    let one = m.int(1);
    let bytes = m.shl(one, size);
    let ones = m.b.count_ones(mask, width(32));
    let c = m.eq(ones, bytes);
    let zero = m.c(3, 0);
    let full = m.eq(opcode, zero);
    m.when(full, |m| m.req(c));
    let all = m.shl(one, bytes);
    let all = m.sub(all, one);
    let lane = m.bits(addr, 1, 0);
    let lanes = m.shl(all, lane);
    let other = m.not(lanes);
    let wide = m.zx(mask, 32);
    let outside_lanes = m.band(wide, other);
    let zero = m.int(0);
    let c = m.eq(outside_lanes, zero);
    m.req(c);
    let below = m.sub(bytes, one);
    let unaligned = m.band(addr, below);
    let c = m.eq(unaligned, zero);
    m.req(c);
    let two = m.c(2, 2);
    let c = m.le(size, two);
    m.req(c);
    for (high, low) in [(31, 2), (1, 0)] {
        let left = m.bits(addr, high, low);
        let right = m.bits(outside, high, low);
        let c = m.eq(left, right);
        m.req(c);
    }
    single(harness, m, |it| vec![0x4000_0000 + ((it % 64) << 2)])
}

/// The SPI item whose inline constraints pin every field.
///
/// ```systemverilog
/// rand bit [7:0] opcode;  rand bit write_command;  rand bit [3:0] num_lanes;
/// rand int unsigned dummy_cycles, read_size;
/// rand bit [7:0] address_q[$], payload_q[$];
/// constraint limits_c { address_q.size() <= 4; payload_q.size() <= 64; }
/// // randomize() with
/// { opcode == local::opcode; write_command == local::write_command;
///   num_lanes == local::num_lanes; dummy_cycles == local::dummy_cycles;
///   address_q.size() == num_addr_bytes;
///   foreach (address_q[i]) { address_q[i] == local::address_q[i]; }
///   if (num_lanes == 0) { read_size == 0; payload_q.size() == 0; }
///   else if (write_command) {
///     read_size == 0; payload_q.size() == local::payload_q.size();
///     foreach (payload_q[i]) { payload_q[i] == local::payload_q[i]; }
///   } else { read_size == local::read_size; payload_q.size() == 0; } }
/// ```
/// Outside: `opcode = it`, `write_command = it[0]`, `num_lanes = it % 5 == 0 ? 0 : 4`,
/// `num_addr_bytes = 3 + it[1]`, `dummy_cycles = it % 9`, `read_size = 1 + it % 32`,
/// `address_q[i] = it + i`, `payload_q` of `1 + it % 16` elements `it ^ i`.
/// The sizes follow from outside values: one model for each pair of sizes.
fn t07(harness: &mut Harness) -> Call {
    let mut models = Vec::new();
    for address_bytes in [3, 4] {
        for payload in 0..=16 {
            models.push(harness.add(spi(address_bytes, payload).finish()));
        }
    }
    Box::new(move |harness, it| {
        let lanes = if it % 5 == 0 { 0 } else { 4 };
        let write = it & 1;
        let address_bytes = 3 + (it >> 1 & 1);
        let payload = if lanes != 0 && write == 1 {
            1 + it % 16
        } else {
            0
        };
        let mut outside = vec![it & 0xff, write, lanes, it % 9, 1 + it % 32];
        outside.extend((0..address_bytes).map(|i| (it + i) & 0xff));
        outside.extend((0..payload).map(|i| (it ^ i) & 0xff));
        let model = &models[((address_bytes - 3) * 17 + payload) as usize];
        harness.solve(model, &outside).map(drop)
    })
}

fn spi(address_bytes: usize, payload: usize) -> M {
    let mut m = M::new();
    let fields = [8, 1, 4, 32, 32].map(|bits| m.var(bits));
    let [opcode, write, lanes, dummy, read_size] = fields;
    let address = m.vars(address_bytes, 8);
    let data = m.vars(payload, 8);
    let outside = [8, 1, 4, 32, 32].map(|bits| m.known(bits));
    let [l_opcode, l_write, l_lanes, l_dummy, l_read_size] = outside;
    let pinned = [
        (opcode, l_opcode),
        (write, l_write),
        (lanes, l_lanes),
        (dummy, l_dummy),
    ];
    for (field, value) in pinned {
        let c = m.eq(field, value);
        m.req(c);
    }
    for element in address {
        let value = m.known(8);
        let c = m.eq(element, value);
        m.req(c);
    }
    let zero = m.c(4, 0);
    let single = m.eq(lanes, zero);
    let zero = m.int(0);
    let empty = m.eq(read_size, zero);
    let all = m.eq(read_size, l_read_size);
    m.when_else(
        single,
        |m| m.req(empty),
        |m| m.when_else(write, |m| m.req(empty), |m| m.req(all)),
    );
    for element in data {
        let value = m.known(8);
        let c = m.eq(element, value);
        m.req(c);
    }
    m
}

/// riscv-dv registers.
///
/// ```systemverilog
/// rand reg_t ra, sp, tp, scratch_reg, pmp_reg[2], gpr[4];   // 32 registers
/// constraint ra_c { !(ra inside {reserved_regs}); ra != ZERO; }
/// constraint reg_c {
///   !(sp inside {GP, RA, ZERO});  !(tp inside {GP, RA, ZERO, sp});
///   !(scratch_reg inside {ZERO, sp, tp, ra, GP});
///   foreach (pmp_reg[i]) { !(pmp_reg[i] inside {ZERO, sp, tp, scratch_reg}); }
///   unique {pmp_reg};
///   foreach (gpr[i]) { !(gpr[i] inside {sp, tp, scratch_reg, pmp_reg, ZERO, RA, GP}); }
///   unique {gpr};
/// }
/// ```
/// Outside: `reserved_regs = {1 + it % 31, 1 + (it * 7) % 31, 1 + (it * 13) % 31}`.
fn t08(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let [ra, sp, tp, scratch] = [(); 4].map(|()| m.var(5));
    let pmp = m.vars(2, 5);
    let gpr = m.vars(4, 5);
    let reserved = [(); 3].map(|()| m.known(5));
    let [zero, link, global] = [0, 1, 3].map(|register| m.c(5, register));

    exclude(&mut m, ra, &reserved);
    let c = m.ne(ra, zero);
    m.req(c);
    exclude(&mut m, sp, &[global, link, zero]);
    exclude(&mut m, tp, &[global, link, zero, sp]);
    exclude(&mut m, scratch, &[zero, sp, tp, ra, global]);
    for &register in &pmp {
        exclude(&mut m, register, &[zero, sp, tp, scratch]);
    }
    let c = m.b.unique(&pmp);
    m.req(c);
    for &register in &gpr {
        let taken = [sp, tp, scratch, pmp[0], pmp[1], zero, link, global];
        exclude(&mut m, register, &taken);
    }
    let c = m.b.unique(&gpr);
    m.req(c);
    single(harness, m, |it| {
        vec![1 + it % 31, 1 + (it * 7) % 31, 1 + (it * 13) % 31]
    })
}

/// `!(value inside {items})`.
fn exclude(m: &mut M, value: crv::Expr, items: &[crv::Expr]) {
    let found = m.among(value, items);
    let c = m.not(found);
    m.req(c);
}

/// An alert response with its delays.
///
/// ```systemverilog
/// rand trans_e m_trans_type;                 // 3 values
/// rand int unsigned m_ack_delay, m_ack_stable;
/// // randomize() with
/// { m_trans_type == local::m_trans_type;
///   cfg.ack_delay_min <= m_ack_delay && m_ack_delay <= cfg.ack_delay_max;
///   cfg.ack_stable_min <= m_ack_stable && m_ack_stable <= cfg.ack_stable_max; }
/// ```
/// Outside: `m_trans_type = it % 3`, delays `[0, 1 + it % 100]`, stable `[0, 4]`.
fn t09(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let kind = m.var_in(2, &[0..=2]);
    let [delay, stable] = [(); 2].map(|()| m.var(32));
    let wanted = m.known(2);
    let c = m.eq(kind, wanted);
    m.req(c);
    for value in [delay, stable] {
        let (low, high) = (m.known(32), m.known(32));
        let c = m.within(value, low, high);
        m.req(c);
    }
    single(harness, m, |it| vec![it % 3, 0, 1 + it % 100, 0, 4])
}

/// A compressed instruction's immediate.
///
/// ```systemverilog
/// rand bit [31:0] imm;
/// constraint imm_val_c {
///   if (imm_type inside {NZIMM, NZUIMM}) {
///     imm[5:0] != 0;
///     if (instr_name == C_LUI) { imm[31:5] == 0; }
///     if (instr_name inside {C_SRAI, C_SRLI, C_SLLI}) { imm[31:5] == 0; }
///   }
///   if (instr_name == C_ADDI4SPN) { imm[1:0] == 0; }
/// }
/// ```
/// Outside: `instr_name = it % 6` (`C_LUI` is 0), `imm_type = (it / 6) % 3`
/// (`IMM` is 0).
fn t10(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let imm = m.var(32);
    let name = m.known(32);
    let kind = m.known(32);
    let nonzero = m.inside(kind, &[1..=2]);
    let low = m.bits(imm, 5, 0);
    let zero = m.c(6, 0);
    let low_set = m.ne(low, zero);
    let high = m.bits(imm, 31, 5);
    let zero = m.c(27, 0);
    let short = m.eq(high, zero);
    m.when(nonzero, |m| {
        m.req(low_set);
        for names in [0..=0, 1..=3] {
            let named = m.inside(name, &[names]);
            m.when(named, |m| m.req(short));
        }
    });
    let four = m.int(4);
    let scaled = m.eq(name, four);
    let bottom = m.bits(imm, 1, 0);
    let zero = m.c(2, 0);
    let aligned = m.eq(bottom, zero);
    m.when(scaled, |m| m.req(aligned));
    single(harness, m, |it| vec![it % 6, (it / 6) % 3])
}

/// KMAC name and customization strings.
///
/// ```systemverilog
/// rand int unsigned fname_len, custom_str_len;
/// rand byte fname_arr[], custom_str_arr[];
/// constraint prefix_len_c {
///   fname_len + custom_str_len <= 36;
///   fname_arr.size() == fname_len;  custom_str_arr.size() == custom_str_len;
/// }
/// constraint prefix_is_char_c {
///   foreach (fname_arr[i]) { fname_arr[i] inside {32, [65:90], [97:122]}; }
///   foreach (custom_str_arr[i]) { custom_str_arr[i] inside {32, [65:90], [97:122]}; }
/// }
/// constraint bound_c { fname_len <= 36; custom_str_len <= 36; }
/// ```
/// The sizes are random: the lengths first, then each array with the model of its
/// size. The bytes are compared as 8 bits, which gives what 32 bits would.
fn t11(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let [name, custom] = [(); 2].map(|()| m.var(32));
    let limit = m.int(36);
    let total = m.add(name, custom);
    for value in [total, name, custom] {
        let c = m.le(value, limit);
        m.req(c);
    }
    let lengths = harness.add(m.finish());
    let strings: Vec<_> = (0..=36)
        .map(|size| {
            let mut m = M::new();
            for byte in m.vars(size, 8) {
                let c = m.inside(byte, &[32..=32, 65..=90, 97..=122]);
                m.req(c);
            }
            harness.add(m.finish())
        })
        .collect();
    Box::new(move |harness, _| {
        let at = harness.solve(&lengths, &[])?;
        for length in [harness.value(at), harness.value(at + 1)] {
            if length > 0 {
                harness.solve(&strings[length as usize], &[])?;
            }
        }
        Ok(())
    })
}

/// A memory response delay.
///
/// ```systemverilog
/// rand int rsp_delay;
/// constraint rsp_delay_dist_c {
///   cfg.rsp_mode == NORMAL_RSP ->
///     { rsp_delay dist {[0:10] := 45, [10:50] := 45, [50:100] := 8, [100:200] := 2}; }
///   cfg.rsp_mode == ZERO_DELAY_RSP -> { rsp_delay == 0; }
///   cfg.rsp_mode == FIXED_DELAY_RSP -> { rsp_delay == cfg.inter_data_cycle_fixed_delay; }
/// }
/// ```
/// Outside: `rsp_mode = (it / 100) % 3`, the fixed delay is 7.
/// Left out: the `dist` weights.
fn t12(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let delay = m.var(32);
    let mode = m.known(32);
    let fixed = m.known(32);
    let listed = m.inside(delay, &[0..=200]);
    let zero = m.int(0);
    let none = m.eq(delay, zero);
    let held = m.eq(delay, fixed);
    for (value, c) in [(0, listed), (1, none), (2, held)] {
        let value = m.int(value);
        let selected = m.eq(mode, value);
        m.when(selected, |m| m.req(c));
    }
    single(harness, m, |it| vec![(it / 100) % 3, 7])
}

/// An AXI master's address, three `std::randomize` calls.
///
/// ```systemverilog
/// std::randomize(len) with {
///   len <= this.max_len;
///   wrap -> len inside {8'd1, 8'd3, 8'd7, 8'd15}; };
/// std::randomize(size) with { 2**size <= AXI_STRB_WIDTH; };
/// std::randomize(addr) with {
///   addr >= addr_begin;  addr <= addr_end;
///   addr + ((len + 1) << size) <= addr_end; };
/// ```
/// Outside: `addr_begin = 32'h1000_0000`, `addr_end = 32'h1fff_ffff`,
/// `max_len = 15`, `wrap = it[0]`, `AXI_STRB_WIDTH = 8`.
fn t13(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let len = m.var(8);
    let max = m.known(32);
    let wrap = m.known(1);
    let wide = m.zx(len, 32);
    let c = m.le(wide, max);
    m.req(c);
    let c = m.inside(len, &[1..=1, 3..=3, 7..=7, 15..=15]);
    m.when(wrap, |m| m.req(c));
    let lengths = harness.add(m.finish());

    let mut m = M::new();
    let size = m.var(3);
    let one = m.int(1);
    let bytes = m.shl(one, size);
    let eight = m.int(8);
    let c = m.le(bytes, eight);
    m.req(c);
    let sizes = harness.add(m.finish());

    let mut m = M::new();
    let addr = m.var(32);
    let [begin, end] = [(); 2].map(|()| m.known(32));
    let len = m.known(8);
    let size = m.known(3);
    let c = m.ge(addr, begin);
    m.req(c);
    let c = m.le(addr, end);
    m.req(c);
    let beats = m.zx(len, 32);
    let one = m.int(1);
    let beats = m.add(beats, one);
    let bytes = m.shl(beats, size);
    let last = m.add(addr, bytes);
    let c = m.le(last, end);
    m.req(c);
    let addresses = harness.add(m.finish());

    Box::new(move |harness, it| {
        let at = harness.solve(&lengths, &[15, it & 1])?;
        let len = harness.value(at);
        let at = harness.solve(&sizes, &[])?;
        let size = harness.value(at);
        let outside = [0x1000_0000, 0x1fff_ffff, len, size];
        harness.solve(&addresses, &outside).map(drop)
    })
}

/// A flash operation and its data.
///
/// ```systemverilog
/// rand flash_op_t flash_op;        // {op_e op; bit [31:0] num_words; bit [19:0] addr;}
/// rand bit [31:0] flash_op_data[$];
/// constraint flash_op_c {
///   flash_op.op inside {Read, Program, Erase};  flash_op.num_words inside {[1:32]};
///   flash_op.addr[1:0] == 0;
/// }
/// constraint flash_op_data_c {
///   solve flash_op.op, flash_op.num_words before flash_op_data;
///   if (flash_op.op inside {Read, Program}) flash_op_data.size() == flash_op.num_words;
///   else flash_op_data.size() == 0;
/// }
/// ```
/// The size is random: the operation first, then the data with the model of its size.
fn t14(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let _op = m.var_in(2, &[0..=2]);
    let words = m.var(32);
    let addr = m.var(20);
    let c = m.inside(words, &[1..=32]);
    m.req(c);
    let low = m.bits(addr, 1, 0);
    let zero = m.c(2, 0);
    let c = m.eq(low, zero);
    m.req(c);
    let operations = harness.add(m.finish());
    let data: Vec<_> = (0..=32)
        .map(|size| {
            let mut m = M::new();
            m.vars(size, 32);
            harness.add(m.finish())
        })
        .collect();
    Box::new(move |harness, _| {
        let at = harness.solve(&operations, &[])?;
        let size = if harness.value(at) < 2 {
            harness.value(at + 1) as usize
        } else {
            0
        };
        if size > 0 {
            harness.solve(&data[size], &[])?;
        }
        Ok(())
    })
}
