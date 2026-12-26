// SPDX-License-Identifier: MIT

//! The 12 hard problems. Each comment gives the constraints, shortened where two
//! variables have the same ones, and after "outside" the values of the testbench's
//! `it`th call.

use crv::Expr;

use crate::build::{M, width};
use crate::{Call, Harness, Problem, problem};

pub(crate) const PROBLEMS: [Problem; 14] = [
    problem("h01", true, h01),
    problem("h02", false, h02),
    problem("h03", true, h03),
    problem("h04", false, h04),
    problem("h05", false, h05),
    problem("h06", false, h06),
    problem("h06paren", false, h06_paren),
    problem("h07", true, h07),
    problem("h08", false, h08),
    problem("h09", false, h09),
    problem("h10", false, h10),
    problem("h11", false, h11),
    problem("h12", true, h12),
    problem("h12table", true, h12_table),
];

/// DMA address ranges. The destination has the constraints of the source, with its
/// own variables and `dst_addr_in_range`.
///
/// ```systemverilog
/// rand bit handshake, src_chunk_wrap, dst_chunk_wrap, src_addr_inc, dst_addr_inc,
///          mem_range_valid, ends_at_limit;
/// rand bit [63:0] src_addr, dst_addr, soc_system_src_base_addr, soc_system_dst_base_addr;
/// rand bit [31:0] mem_range_base, mem_range_limit, total_data_size, chunk_data_size;
/// rand width_e per_transfer_width;    // 0, 1, 2
/// rand asid_e src_asid, dst_asid;     // Internal = 7, SocSystem = 9, SocControl = 10
/// rand opc_e opcode;                  // Copy = 0, Sha256, Sha384, Sha512
/// soc_system_src_base_addr <= 64'hFFFF_FFFF_FFFF_FFFF - 32'hFFFF_FFFF;
/// soc_system_src_base_addr[1:0] == 0;
/// solve mem_range_base, mem_range_limit before src_addr;  solve src_addr before dst_addr;
/// if (valid_dma_config) {
///   per_transfer_width == 2 -> src_addr[1:0] == 0;
///   per_transfer_width == 1 -> src_addr[0] == 0;
///   src_asid != SocSystem -> src_addr[63:32] == 0;
///   if (mem_range_valid && src_asid == Internal && dst_asid != Internal) {
///     if (src_addr_in_range) {
///       src_addr >= mem_range_base;  src_addr <= mem_range_limit;
///       mem_range_limit - src_addr >= chunk_data_size - 1;
///       if (!src_chunk_wrap) mem_range_limit - src_addr >= total_data_size - 1;
///       ends_at_limit -> mem_range_limit - src_addr ==
///                        (src_chunk_wrap ? chunk_data_size : total_data_size) - 1;
///     } else {
///       src_addr < mem_range_base || src_addr > mem_range_limit || mem_range_limit
///         - src_addr < (src_chunk_wrap ? chunk_data_size : total_data_size) - 1;
///       ends_at_limit -> mem_range_limit - src_addr ==
///                        (src_chunk_wrap ? chunk_data_size : total_data_size) - 2;
///     }
///   }
/// }
/// if (src_asid == SocSystem)
///   src_addr >= soc_system_src_base_addr &&
///   src_addr - soc_system_src_base_addr <= 32'hFFFF_FFFF - total_data_size;
/// if (src_asid == dst_asid) {
///   if (src_asid == SocSystem)
///     (dst_addr - dst_base > src_addr - src_base + total_data_size + 'h10) ||
///     (src_addr - src_base > dst_addr - dst_base + total_data_size + 'h10);
///   else (dst_addr > src_addr + total_data_size + 'h10) ||
///        (src_addr > dst_addr + total_data_size + 'h10);
/// }
/// solve mem_range_limit before total_data_size, chunk_data_size;
/// if (valid_dma_config) {
///   total_data_size inside {[1:1024]};
///   total_data_size - 1 <= mem_range_limit - mem_range_base;  total_data_size > 0;
///   chunk_data_size - 1 <= mem_range_limit - mem_range_base;  chunk_data_size > 0;
/// } else per_transfer_width selects total_data_size inside {[1:'h04_0000 << width]};
/// if (handshake) soft chunk_data_size inside {[1:256]};
/// if (per_transfer_width == 2 || !src_addr_inc || !dst_addr_inc) chunk_data_size[1:0] == 0;
/// else per_transfer_width == 1 -> chunk_data_size[0] == 0;
/// if (chunk_data_size < total_data_size) {
///   opcode inside {Sha256, Sha384, Sha512} -> chunk_data_size[1:0] == 0;
///   (dst_addr_inc && !dst_chunk_wrap) -> chunk_data_size[1:0] == 0;
///   (src_addr_inc && !src_chunk_wrap) -> chunk_data_size[1:0] == 0;
///   per_transfer_width == 2 -> chunk_data_size[1:0] == 0;
///   per_transfer_width == 1 -> chunk_data_size[0] == 0;
/// }
/// if (valid_dma_config) mem_range_valid == 1;
/// solve soc_system_src_base_addr, soc_system_dst_base_addr, mem_range_base
///   before mem_range_limit;
/// if (valid_dma_config && mem_range_valid) mem_range_limit >= mem_range_base;
/// ends_at_limit dist {0 := 3, 1 := 1};
/// ```
/// Outside: `valid_dma_config = 1`, `src_addr_in_range = it % 8 != 0`,
/// `dst_addr_in_range = it % 8 != 1`.
/// Left out: the `soft` constraint and the `dist` weights.
fn h01(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let [
        handshake,
        src_wrap,
        dst_wrap,
        src_inc,
        dst_inc,
        range_valid,
        ends,
    ] = [(); 7].map(|()| m.var(1));
    let [src, dst, src_soc, dst_soc] = [(); 4].map(|()| m.var(64));
    let [base, limit, total, chunk] = [(); 4].map(|()| m.var(32));
    let transfer = m.var_in(2, &[0..=2]);
    let [src_asid, dst_asid] = [(); 2].map(|()| m.var_in(4, &[7..=7, 9..=10]));
    let opcode = m.var_in(4, &[0..=3]);
    let valid = m.known(1);
    let src_in_range = m.known(1);
    let dst_in_range = m.known(1);

    let [internal, system] = [7, 9].map(|asid| m.c(4, asid));
    let [byte_2, byte_4] = [1, 2].map(|width| m.c(2, width));
    let zero_2 = m.c(2, 0);
    let zero_1 = m.c(1, 0);
    let zero_32 = m.int(0);
    let one_32 = m.int(1);
    let one_64 = m.c(64, 1);
    let two_64 = m.c(64, 2);
    let max_32 = m.int(0xffff_ffff);
    let ones_64 = m.c(64, u64::MAX);
    let [base_64, limit_64, total_64, chunk_64] =
        [base, limit, total, chunk].map(|value| m.zx(value, 64));
    let max_64 = m.zx(max_32, 64);
    let base_bound = m.sub(ones_64, max_64);
    for soc in [src_soc, dst_soc] {
        let c = m.le(soc, base_bound);
        m.req(c);
        let low = m.bits(soc, 1, 0);
        let c = m.eq(low, zero_2);
        m.req(c);
    }

    m.before(&[base, limit], &[src]);
    m.before(&[src], &[dst]);
    let sides = [
        (src, src_asid, dst_asid, src_soc, src_wrap, src_in_range),
        (dst, dst_asid, src_asid, dst_soc, dst_wrap, dst_in_range),
    ];
    for (addr, asid, other, soc, wrap, in_range) in sides {
        m.when(valid, |m| {
            let is_4 = m.eq(transfer, byte_4);
            let low = m.bits(addr, 1, 0);
            let c = m.eq(low, zero_2);
            m.when(is_4, |m| m.req(c));
            let is_2 = m.eq(transfer, byte_2);
            let low = m.bits(addr, 0, 0);
            let c = m.eq(low, zero_1);
            m.when(is_2, |m| m.req(c));
            let elsewhere = m.ne(asid, system);
            let high = m.bits(addr, 63, 32);
            let c = m.eq(high, zero_32);
            m.when(elsewhere, |m| m.req(c));
            let from = m.eq(asid, internal);
            let to = m.ne(other, internal);
            let guarded = m.all(&[range_valid, from, to]);
            m.when(guarded, |m| {
                let left = m.sub(limit_64, addr);
                let size = m.b.select(wrap, chunk_64, total_64);
                let unwrapped = m.not(wrap);
                m.when_else(
                    in_range,
                    |m| {
                        let c = m.ge(addr, base_64);
                        m.req(c);
                        let c = m.le(addr, limit_64);
                        m.req(c);
                        let last = m.sub(chunk_64, one_64);
                        let c = m.ge(left, last);
                        m.req(c);
                        let last = m.sub(total_64, one_64);
                        let c = m.ge(left, last);
                        m.when(unwrapped, |m| m.req(c));
                        let last = m.sub(size, one_64);
                        let c = m.eq(left, last);
                        m.when(ends, |m| m.req(c));
                    },
                    |m| {
                        let below = m.lt(addr, base_64);
                        let above = m.gt(addr, limit_64);
                        for (guard, bytes) in [(unwrapped, total_64), (wrap, chunk_64)] {
                            let last = m.sub(bytes, one_64);
                            let short = m.lt(left, last);
                            let c = m.any(&[below, above, short]);
                            m.when(guard, |m| m.req(c));
                        }
                        let last = m.sub(size, two_64);
                        let c = m.eq(left, last);
                        m.when(ends, |m| m.req(c));
                    },
                );
            });
        });
        let here = m.eq(asid, system);
        m.when(here, |m| {
            let above = m.ge(addr, soc);
            let offset = m.sub(addr, soc);
            let room = m.sub(max_64, total_64);
            let fits = m.le(offset, room);
            let c = m.and(above, fits);
            m.req(c);
        });
    }

    let same = m.eq(src_asid, dst_asid);
    m.when(same, |m| {
        let system = m.eq(src_asid, system);
        let gap = m.c(64, 0x10);
        let apart = |m: &mut M, left: Expr, right: Expr| {
            let end = m.add(right, total_64);
            let end = m.add(end, gap);
            let after = m.gt(left, end);
            let end = m.add(left, total_64);
            let end = m.add(end, gap);
            let before = m.gt(right, end);
            m.or(after, before)
        };
        m.when_else(
            system,
            |m| {
                let dst_offset = m.sub(dst, dst_soc);
                let src_offset = m.sub(src, src_soc);
                let c = apart(m, dst_offset, src_offset);
                m.req(c);
            },
            |m| {
                let c = apart(m, dst, src);
                m.req(c);
            },
        );
    });

    m.before(&[limit], &[total, chunk]);
    m.when_else(
        valid,
        |m| {
            let c = m.inside(total, &[1..=1024]);
            m.req(c);
        },
        |m| {
            for (value, most) in [(0, 0x04_0000), (1, 0x08_0000), (2, 0x10_0000)] {
                let value = m.c(2, value);
                let selected = m.eq(transfer, value);
                let c = m.inside(total, &[1..=most]);
                m.when(selected, |m| m.req(c));
            }
        },
    );
    m.when(valid, |m| {
        let span = m.sub(limit, base);
        for size in [total, chunk] {
            let last = m.sub(size, one_32);
            let c = m.le(last, span);
            m.req(c);
            let c = m.gt(size, zero_32);
            m.req(c);
        }
    });
    // `handshake` is only in the `soft` constraint.
    let _ = handshake;

    let chunk_low = m.bits(chunk, 1, 0);
    let word = m.eq(chunk_low, zero_2);
    let chunk_bit = m.bits(chunk, 0, 0);
    let half = m.eq(chunk_bit, zero_1);
    let is_4 = m.eq(transfer, byte_4);
    let is_2 = m.eq(transfer, byte_2);
    let src_fixed = m.not(src_inc);
    let dst_fixed = m.not(dst_inc);
    let words = m.any(&[is_4, src_fixed, dst_fixed]);
    m.when_else(words, |m| m.req(word), |m| m.when(is_2, |m| m.req(half)));
    let parts = m.lt(chunk, total);
    m.when(parts, |m| {
        let hash = m.inside(opcode, &[1..=3]);
        m.when(hash, |m| m.req(word));
        for (inc, wrap) in [(dst_inc, dst_wrap), (src_inc, src_wrap)] {
            let unwrapped = m.not(wrap);
            let linear = m.and(inc, unwrapped);
            m.when(linear, |m| m.req(word));
        }
        m.when(is_4, |m| m.req(word));
        m.when(is_2, |m| m.req(half));
    });

    m.when(valid, |m| m.req(range_valid));
    m.before(&[src_soc, dst_soc, base], &[limit]);
    let both = m.and(valid, range_valid);
    let c = m.ge(limit, base);
    m.when(both, |m| m.req(c));

    let model = harness.add(m.finish());
    Box::new(move |harness, it| {
        let outside = [1, u64::from(it % 8 != 0), u64::from(it % 8 != 1)];
        harness.solve(&model, &outside).map(drop)
    })
}

/// An AXI transaction.
///
/// ```systemverilog
/// rand txn_e m_txn_type;              // int: WRITE_REQ = 0, WRITE_RSP = 1, 2, 3
/// rand ver_e m_axi_version;  rand lite_e m_lite;     // AXI5 = 1, LITE = 0
/// rand bit [15:0] m_id, m_user;  rand bit [63:0] m_addr;
/// rand bit [127:0] m_data[$];  rand bit [15:0] m_wstrb[$];  rand logic m_last[$];
/// rand bit [7:0] m_len;  rand size_e m_size;  rand burst_e m_burst;  // INCR = 1
/// rand lock_e m_lock;  rand mem_e m_mem_type;        // int, 13 values
/// rand atop_e m_atop_type;            // 0 to 4
/// rand bit [5:0] m_atop;  rand bit m_atop_endianness;  rand bit [2:0] m_atop_op;
/// rand bit m_trace;
/// rand int unsigned m_delay_cycle_chan_X, m_delay_cycle_chan_W, m_delay_cycle_flits[$];
/// 2**m_size <= cfg.data_width/8;
/// m_data, m_wstrb, m_last, m_delay_cycle_flits have size m_len + 1;
/// foreach (m_last[i]) m_last[i] == (i == m_last.size() - 1);
/// m_atop_type inside {1, 2, 3} -> m_size inside {0, 1, 2, 3} && m_burst == INCR;
/// m_atop_type == 4 -> m_size inside {1, 2, 3, 4, 5};
/// m_burst == INCR;  m_delay_cycle_chan_X <= cfg.max_delay;  m_mem_type != 12;
/// m_axi_version == AXI5 -> m_lite != LITE;
/// m_lite == LITE -> 2**m_size == cfg.data_width/8 && m_addr == m_addr + m_addr %
///   (cfg.data_width/8) && m_len == 0 && m_mem_type == 0 && m_lock == 0;
/// foreach (m_wstrb[i]) m_txn_type == WRITE_REQ -> $countones(m_wstrb[i]) <= 2**m_size;
/// m_txn_type == WRITE_REQ -> m_delay_cycle_chan_W <= cfg.max_delay;
/// foreach (m_delay_cycle_flits[i]) m_delay_cycle_flits[i] <= cfg.max_delay;
/// m_txn_type == WRITE_RSP -> m_len == 0;
/// m_axi_version == AXI4 -> m_atop_type == 0 && m_trace == 0;  m_trace == 0;
/// if (m_atop_type == 2 || m_atop_type == 1)
///   m_atop == (m_atop_type || (m_atop_endianness << 3) || m_atop_op);
/// else m_atop == m_atop_type;
/// m_atop_type != 0 -> m_lock == 0 && m_addr == m_addr + m_addr % m_size;
/// (m_lock == 1) || m_atop_type != 0 -> m_mem_type inside {0, 1};
/// solve m_atop_type before m_atop, m_mem_type, m_lock, m_size;
/// solve m_lock before m_mem_type;  solve m_axi_version before m_txn_type, m_lite;
/// solve m_size before m_wstrb;  solve m_txn_type before m_len, m_mem_type;
/// solve m_len before m_data, m_last, m_wstrb, m_delay_cycle_flits;
/// m_id <= 2**cfg.id_width-1;  m_addr <= 2**cfg.addr_width-1;
/// m_user <= 2**cfg.user_width-1;
/// foreach (m_data[i]) m_data[i] <= 2**cfg.data_width-1;
/// foreach (m_wstrb[i]) m_wstrb[i] <= 2**(cfg.data_width/8)-1;
/// ```
/// Outside: `data_width = 64`, `addr_width = 32`, `id_width = user_width = 4`,
/// `max_delay = 10`.
/// The sizes are random: the scalars first, then the elements with the model of the
/// size. `m_data` is two halves of 64 bits.
fn h02(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let txn = m.var_in(32, &[0..=3]);
    let [version, lite] = [(); 2].map(|()| m.var(1));
    let [id, user] = [(); 2].map(|()| m.var(16));
    let addr = m.var(64);
    let len = m.var(8);
    let size = m.var(3);
    let burst = m.var(2);
    let lock = m.var(1);
    let memory = m.var_in(32, &[0..=12]);
    let atop_type = m.var_in(3, &[0..=4]);
    let atop = m.var(6);
    let endianness = m.var(1);
    let op = m.var(3);
    let trace = m.var(1);
    let [delay_x, delay_w] = [(); 2].map(|()| m.var(32));
    let [data_width, addr_width, id_width, user_width, max_delay] = [(); 5].map(|()| m.known(32));

    let eight = m.int(8);
    let one = m.int(1);
    let bytes = m.shl(one, size);
    let strobes = m.sdiv(data_width, eight);
    let c = m.sle(bytes, strobes);
    m.req(c);

    let c = m.inside(atop_type, &[1..=3]);
    let small = m.inside(size, &[0..=3]);
    let one_2 = m.c(2, 1);
    let incr = m.eq(burst, one_2);
    m.when(c, |m| {
        m.req(small);
        m.req(incr);
    });
    let four = m.c(3, 4);
    let compare = m.eq(atop_type, four);
    let c = m.inside(size, &[1..=5]);
    m.when(compare, |m| m.req(c));
    m.req(incr);
    let c = m.le(delay_x, max_delay);
    m.req(c);
    let reserved = m.int(12);
    let c = m.ne(memory, reserved);
    m.req(c);

    let zero_1 = m.c(1, 0);
    let is_lite = m.eq(lite, zero_1);
    let c = m.not(is_lite);
    m.when(version, |m| m.req(c));
    let wide_width = m.zx(data_width, 64);
    let eight_64 = m.c(64, 8);
    let step = m.b.divide_unsigned(wide_width, eight_64);
    let rest = m.urem(addr, step);
    let moved = m.add(addr, rest);
    let aligned = m.eq(addr, moved);
    let zero_8 = m.c(8, 0);
    let single = m.eq(len, zero_8);
    let zero_32 = m.int(0);
    let device = m.eq(memory, zero_32);
    let normal = m.eq(lock, zero_1);
    let full = m.eq(bytes, strobes);
    m.when(is_lite, |m| {
        for c in [full, aligned, single, device, normal] {
            m.req(c);
        }
    });

    let write_request = m.eq(txn, zero_32);
    let c = m.le(delay_w, max_delay);
    m.when(write_request, |m| m.req(c));
    let response = m.eq(txn, one);
    m.when(response, |m| m.req(single));
    let zero_3 = m.c(3, 0);
    let plain = m.eq(atop_type, zero_3);
    let untraced = m.eq(trace, zero_1);
    let axi4 = m.not(version);
    m.when(axi4, |m| {
        m.req(plain);
        m.req(untraced);
    });
    m.req(untraced);

    let [store, load] = [1, 2].map(|kind| m.c(3, kind));
    let is_load = m.eq(atop_type, load);
    let is_store = m.eq(atop_type, store);
    let memory_op = m.or(is_load, is_store);
    let type_set = m.ne(atop_type, zero_3);
    let three = m.int(3);
    let shifted = m.shl(endianness, three);
    let shifted_set = m.ne(shifted, zero_1);
    let op_set = m.ne(op, zero_3);
    let any = m.any(&[type_set, shifted_set, op_set]);
    let any = m.zx(any, 6);
    let combined = m.eq(atop, any);
    let kind = m.zx(atop_type, 6);
    let copied = m.eq(atop, kind);
    m.when_else(memory_op, |m| m.req(combined), |m| m.req(copied));

    let atomic = m.not(plain);
    let wide_size = m.zx(size, 64);
    let rest = m.urem(addr, wide_size);
    let moved = m.add(addr, rest);
    let c = m.eq(addr, moved);
    m.when(atomic, |m| {
        m.req(normal);
        m.req(c);
    });
    let exclusive = m.not(normal);
    let restricted = m.or(exclusive, atomic);
    let c = m.inside(memory, &[0..=1]);
    m.when(restricted, |m| m.req(c));

    m.before(&[atop_type], &[atop, memory, lock, size]);
    m.before(&[lock], &[memory]);
    m.before(&[version], &[txn, lite]);
    m.before(&[txn], &[len, memory]);

    for (value, bits) in [(id, id_width), (user, user_width)] {
        let most = m.shl(one, bits);
        let most = m.sub(most, one);
        let value = m.zx(value, 32);
        let c = m.le(value, most);
        m.req(c);
    }
    let one_64 = m.c(64, 1);
    let most = m.shl(one_64, addr_width);
    let most = m.sub(most, one_64);
    let c = m.le(addr, most);
    m.req(c);
    let scalars = harness.add(m.finish());

    let beats: Vec<_> = (1..=256)
        .map(|size| harness.add(beats(size).finish()))
        .collect();
    Box::new(move |harness, _| {
        let cfg = [64, 32, 4, 4, 10];
        let at = harness.solve(&scalars, &cfg)?;
        let (txn, len, size) = (
            harness.value(at),
            harness.value(at + 6),
            harness.value(at + 7),
        );
        harness
            .solve(&beats[len as usize], &[txn, size, 64, 10])
            .map(drop)
    })
}

/// The arrays of [`h02`] with `count` elements.
fn beats(count: usize) -> M {
    let mut m = M::new();
    let [low, high] = [(); 2].map(|()| m.vars(count, 64));
    let strobes = m.vars(count, 16);
    let last = m.vars(count, 1);
    let delays = m.vars(count, 32);
    let txn = m.known(32);
    let size = m.known(3);
    let data_width = m.known(32);
    let max_delay = m.known(32);

    let zero_32 = m.int(0);
    let write_request = m.eq(txn, zero_32);
    let one = m.int(1);
    let eight = m.int(8);
    let bytes = m.shl(one, size);
    let lanes = m.sdiv(data_width, eight);
    let most = m.shl(one, lanes);
    let most = m.sub(most, one);
    let zero_64 = m.c(64, 0);
    let all_64 = m.c(64, u64::MAX);
    for i in 0..count {
        let expected = m.c(1, u64::from(i == count - 1));
        let c = m.eq(last[i], expected);
        m.req(c);
        let ones = m.b.count_ones(strobes[i], width(32));
        let c = m.sle(ones, bytes);
        m.when(write_request, |m| m.req(c));
        let c = m.le(delays[i], max_delay);
        m.req(c);
        let c = m.eq(high[i], zero_64);
        m.req(c);
        let c = m.le(low[i], all_64);
        m.req(c);
        let strobe = m.zx(strobes[i], 32);
        let c = m.le(strobe, most);
        m.req(c);
    }
    m
}

/// I2C timings.
///
/// ```systemverilog
/// rand bit [15:0] thigh, tlow, t_r, t_f, thd_sta, tsu_sta, tsu_sto, tsu_dat, thd_dat, t_buf;
/// rand int unsigned t_sda_unstable, t_sda_interference, t_scl_interference;
/// thigh inside {[4 : max]};
/// t_r, t_f, thd_sta, tsu_sto, tsu_dat, thd_dat inside {[min : max]};
/// solve t_r, tsu_dat, thd_dat before tlow;  solve t_r before t_buf;
/// solve t_f, thigh before t_sda_unstable, t_sda_interference;
/// thd_sta > thd_dat + 1;  thd_sta > 3;  tsu_sto > 3 - t_r;  t_buf > thd_dat + 1;
/// if (program_incorrect_regs) {
///   tsu_sta == t_r + t_buf + 1;  tlow == 2;  t_buf == 2;
///   t_sda_unstable == 0;  t_sda_interference == 0;  t_scl_interference == 0;
/// } else {
///   tsu_sta inside {[min : max]};
///   tlow inside {[t_r + tsu_dat + thd_dat + 2 : t_r + tsu_dat + thd_dat + 2 + range]};
///   t_buf inside {[tsu_sta - t_r + 1 : tsu_sta - t_r + 1 + range]};
///   t_sda_unstable inside {[2 : t_r + thigh - 2]};
///   t_sda_interference inside {[2 : t_r + thigh + t_f - 1]};
///   t_scl_interference inside {[2 : t_r + thigh - 3]};
/// }
/// ```
/// Outside: `min = 1`, `max = 20 + it % 200`, `range = max - min`,
/// `program_incorrect_regs = 0`.
fn h03(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let [thigh, tlow, tr, tf, hsta, ssta, ssto, sdat, hdat, tbuf] = [(); 10].map(|()| m.var(16));
    let [unstable, sda, scl] = [(); 3].map(|()| m.var(32));
    let [min, max, range, incorrect] = [32, 32, 32, 1].map(|bits| m.known(bits));
    let [
        thigh_w,
        tlow_w,
        tr_w,
        tf_w,
        hsta_w,
        ssta_w,
        ssto_w,
        sdat_w,
        hdat_w,
        tbuf_w,
    ] = [thigh, tlow, tr, tf, hsta, ssta, ssto, sdat, hdat, tbuf].map(|value| m.zx(value, 32));
    let [one, two, three, four] = [1, 2, 3, 4].map(|value| m.int(value));

    let c = m.within(thigh_w, four, max);
    m.req(c);
    for value in [tr_w, tf_w, hsta_w, ssto_w, sdat_w, hdat_w] {
        let c = m.within(value, min, max);
        m.req(c);
    }
    m.before(&[tr, sdat, hdat], &[tlow]);
    m.before(&[tr], &[tbuf]);
    m.before(&[tf, thigh], &[unstable, sda]);
    let after_hold = m.add(hdat_w, one);
    let c = m.gt(hsta_w, after_hold);
    m.req(c);
    let c = m.gt(hsta_w, three);
    m.req(c);
    let rest = m.sub(three, tr_w);
    let c = m.gt(ssto_w, rest);
    m.req(c);
    let c = m.gt(tbuf_w, after_hold);
    m.req(c);

    m.when_else(
        incorrect,
        |m| {
            let sum = m.add(tr_w, tbuf_w);
            let sum = m.add(sum, one);
            let c = m.eq(ssta_w, sum);
            m.req(c);
            for value in [tlow_w, tbuf_w] {
                let c = m.eq(value, two);
                m.req(c);
            }
            let zero = m.int(0);
            for value in [unstable, sda, scl] {
                let c = m.eq(value, zero);
                m.req(c);
            }
        },
        |m| {
            let c = m.within(ssta_w, min, max);
            m.req(c);
            let low = m.add(tr_w, sdat_w);
            let low = m.add(low, hdat_w);
            let low = m.add(low, two);
            let high = m.add(low, range);
            let c = m.within(tlow_w, low, high);
            m.req(c);
            let low = m.sub(ssta_w, tr_w);
            let low = m.add(low, one);
            let high = m.add(low, range);
            let c = m.within(tbuf_w, low, high);
            m.req(c);
            let period = m.add(tr_w, thigh_w);
            let most = m.sub(period, two);
            let c = m.within(unstable, two, most);
            m.req(c);
            let most = m.add(period, tf_w);
            let most = m.sub(most, one);
            let c = m.within(sda, two, most);
            m.req(c);
            let most = m.sub(period, three);
            let c = m.within(scl, two, most);
            m.req(c);
        },
    );

    let model = harness.add(m.finish());
    Box::new(move |harness, it| {
        let max = 20 + it % 200;
        harness.solve(&model, &[1, max, max - 1, 0]).map(drop)
    })
}

/// Memory partitions.
///
/// ```systemverilog
/// rand bit [31:0] m_max_mem_size, m_min_mem_size, m_max_partition_size,
///                 m_min_partition_size, m_mem_size;
/// rand int m_max_num_partition, m_num_partitions, m_partition_size[];
/// rand region_e m_mem_regions;        // int: CLOSE = 0, EXTREME = 1, RANDOM = 2
/// rand bit [31:0] m_low_addr[], m_high_addr[];
/// if (m_mem_regions == CLOSE) m_mem_size == m_min_mem_size;
/// else if (m_mem_regions == EXTREME) m_mem_size == m_max_mem_size;
/// else m_mem_size inside {[m_min_mem_size : m_max_mem_size]};
/// m_num_partitions >= 2;  m_num_partitions <= m_max_num_partition;
/// the three arrays have size m_num_partitions;
/// foreach (m_partition_size[i]) m_partition_size[i] inside
///   {[m_min_partition_size : m_max_partition_size]};
/// foreach (m_low_addr[i]) m_high_addr[i] - m_low_addr[i] == m_partition_size[i];
/// m_high_addr[m_num_partitions-1] - m_low_addr[0] == m_mem_size;
/// foreach (m_low_addr[i]) m_high_addr[i] > m_low_addr[i];
/// foreach (m_low_addr[i]) if (i > 0) m_low_addr[i] > m_high_addr[i-1];
/// solve m_num_partitions, m_partition_size, m_mem_size before m_low_addr, m_high_addr;
/// solve m_mem_regions before m_mem_size;
/// solve m_max_partition_size, m_min_partition_size before m_partition_size;
/// // randomize() with
/// { m_max_mem_size == 64*512; m_min_mem_size == 32*512;
///   m_max_partition_size == 8*512; m_min_partition_size == 512;
///   m_max_num_partition == 8; }
/// ```
/// The size is random: the scalars first, then the arrays with the model of the
/// size.
fn h04(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let [max_mem, min_mem, max_size, min_size] = [(); 4].map(|()| m.var(32));
    let max_count = m.var(32);
    let regions = m.var_in(32, &[0..=2]);
    let memory = m.var(32);
    let count = m.var(32);
    for (variable, value) in [
        (max_mem, 64 * 512),
        (min_mem, 32 * 512),
        (max_size, 8 * 512),
        (min_size, 512),
        (max_count, 8),
    ] {
        let value = m.int(value);
        let c = m.eq(variable, value);
        m.req(c);
    }
    let [close, extreme] = [0, 1].map(|value| m.int(value));
    let is_close = m.eq(regions, close);
    let is_extreme = m.eq(regions, extreme);
    let smallest = m.eq(memory, min_mem);
    let largest = m.eq(memory, max_mem);
    let between = m.within(memory, min_mem, max_mem);
    m.when_else(
        is_close,
        |m| m.req(smallest),
        |m| m.when_else(is_extreme, |m| m.req(largest), |m| m.req(between)),
    );
    let two = m.int(2);
    let c = m.sle(two, count);
    m.req(c);
    let c = m.sle(count, max_count);
    m.req(c);
    m.before(&[regions], &[memory]);
    let scalars = harness.add(m.finish());

    let partitions: Vec<_> = (2..=8)
        .map(|count| harness.add(partitions(count).finish()))
        .collect();
    Box::new(move |harness, _| {
        let at = harness.solve(&scalars, &[])?;
        let [max_size, min_size, memory, count] = [2, 3, 6, 7].map(|i| harness.value(at + i));
        harness
            .solve(
                &partitions[count as usize - 2],
                &[min_size, max_size, memory],
            )
            .map(drop)
    })
}

/// The arrays of [`h04`] with `count` elements.
fn partitions(count: usize) -> M {
    let mut m = M::new();
    let sizes = m.vars(count, 32);
    let low = m.vars(count, 32);
    let high = m.vars(count, 32);
    let [min_size, max_size, memory] = [(); 3].map(|()| m.known(32));
    for i in 0..count {
        let c = m.ge(sizes[i], min_size);
        m.req(c);
        let c = m.le(sizes[i], max_size);
        m.req(c);
        let span = m.sub(high[i], low[i]);
        let c = m.eq(span, sizes[i]);
        m.req(c);
        let c = m.gt(high[i], low[i]);
        m.req(c);
        if i > 0 {
            let c = m.gt(low[i], high[i - 1]);
            m.req(c);
        }
    }
    let span = m.sub(high[count - 1], low[0]);
    let c = m.eq(span, memory);
    m.req(c);
    let addresses: Vec<Expr> = low.iter().chain(&high).copied().collect();
    m.before(&sizes, &addresses);
    m
}

/// Pad multiplexer attributes.
///
/// ```systemverilog
/// rand pad_attr_t mio_pad_attr[61];   // {bit pull_en; bit [8:0] other;}
/// rand bit [115:0] periph_to_mio_oe;  rand bit [7:0] periph_to_mio_map[61];
/// rand outsel_e outsel_value_kind[61];   // Zero = 0, One, HighZ, Pad
/// rand bit [60:0] mio_to_periph_oe;
/// foreach (periph_to_mio_oe[i]) periph_to_mio_oe[i] dist {1 :/ 7, 0 :/ 3};
/// unique {periph_to_mio_map};
/// foreach (periph_to_mio_map[i]) periph_to_mio_map[i] < 116;
/// solve mio_pad_attr before outsel_value_kind, mio_to_periph_oe;
/// solve outsel_value_kind before periph_to_mio_map;
/// foreach (outsel_value_kind[i]) {
///   outsel_value_kind[i] dist {Zero :/ 1, One :/ 2, HighZ :/ 2, Pad :/ 5};
///   if (!mio_pad_attr[i].pull_en) outsel_value_kind[i] != HighZ;
///   outsel_value_kind[i] == Pad -> mio_outsel_legal[i][periph_to_mio_map[i]];
/// }
/// foreach (mio_to_periph_oe[i])
///   if (mio_pad_attr[i].pull_en) mio_to_periph_oe[i] dist {1 :/ 7, 0 :/ 3};
///   else mio_to_periph_oe[i] == 1;
/// ```
/// Outside: `mio_outsel_legal[i][j] = (i*7 + j*13) % 5 < 3`, which never changes and
/// so is the entries of a table. Left out: the `dist` weights. The packed vectors are
/// one variable per bit.
fn h05(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let attributes = m.vars(61, 10);
    let _enables = m.vars(116, 1);
    let map = m.vars(61, 8);
    let kinds = m.vars(61, 2);
    let inputs = m.vars(61, 1);
    let c = m.b.unique(&map);
    m.req(c);
    let count = m.int(116);
    let [high_z, pad] = [2, 3].map(|kind| m.c(2, kind));
    let one = m.c(1, 1);
    for i in 0..61u64 {
        let at = i as usize;
        let (kind, output) = (kinds[at], map[at]);
        let wide = m.zx(output, 32);
        let c = m.lt(wide, count);
        m.req(c);
        let pull = m.bits(attributes[at], 9, 9);
        let other = m.ne(kind, high_z);
        let off = m.not(pull);
        m.when(off, |m| m.req(other));
        let driven = m.eq(inputs[at], one);
        m.when(off, |m| m.req(driven));
        let legal: Vec<u64> = (0..117)
            .map(|j| u64::from((i * 7 + j * 13) % 5 < 3))
            .collect();
        let legal = m.b.table(output, width(1), &legal);
        let is_pad = m.eq(kind, pad);
        m.when(is_pad, |m| m.req(legal));
    }
    m.before(&attributes, &kinds);
    m.before(&attributes, &inputs);
    m.before(&kinds, &map);
    let model = harness.add(m.finish());
    Box::new(move |harness, _| harness.solve(&model, &[]).map(drop))
}

/// Flash protection regions.
///
/// ```systemverilog
/// rand bit [7:0] en_mp_regions;
/// rand region_t mp_regions[8];  // {mubi4_t en, read_en, program_en, erase_en;
///                               //  bit [8:0] start_page, num_pages;}
/// $countones(en_mp_regions) == num_en_mp_regions;
/// foreach (mp_regions[i]) {
///   mp_regions[i].en == (en_mp_regions[i] ? MuBi4True : MuBi4False);
///   mp_regions[i].read_en dist {False :/ 100 - pc, True :/ pc};
///   mp_regions[i].start_page inside {[0 : 31]};
///   mp_regions[i].num_pages inside {[1 : 32 - mp_regions[i].start_page]};
///   mp_regions[i].num_pages <= mp_region_max_pages;
///   if (!allow_mp_region_overlap) foreach (mp_regions[j]) if (i != j)
///     !mp_regions[i].start_page inside {[mp_regions[j].start_page :
///       mp_regions[j].start_page + mp_regions[j].num_pages]};
/// }
/// ```
/// Outside: `num_en_mp_regions = 8`, `pc = 50`, `mp_region_max_pages = 32`,
/// `allow_mp_region_overlap = 0`. Left out: the `dist` weights.
///
/// As written, `!` applies to `start_page` alone, so the constraint forces each
/// `start_page` to 0 or 1. `h06paren` is the intended `!(... inside ...)`.
fn h06(harness: &mut Harness) -> Call {
    flash_regions(harness, false)
}

fn h06_paren(harness: &mut Harness) -> Call {
    flash_regions(harness, true)
}

fn flash_regions(harness: &mut Harness, paren: bool) -> Call {
    let mut m = M::new();
    let mask = m.var(8);
    let mubi: [_; 2] = [6..=6, 9..=9];
    let mut regions = Vec::new();
    for _ in 0..8 {
        let flags = [(); 4].map(|()| m.var_in(4, &mubi));
        let start = m.var(9);
        let pages = m.var(9);
        regions.push((flags[0], start, pages));
    }
    let enabled = m.known(32);
    let max_pages = m.known(32);
    let overlap = m.known(1);
    let ones = m.b.count_ones(mask, width(32));
    let c = m.eq(ones, enabled);
    m.req(c);
    let [on, off] = [6, 9].map(|value| m.c(4, value));
    let [one, pages_total] = [1, 32].map(|value| m.int(value));
    let apart = m.not(overlap);
    for (i, &(enable, start, pages)) in regions.iter().enumerate() {
        let bit = m.bits(mask, i as u32, i as u32);
        let wanted = m.b.select(bit, on, off);
        let c = m.eq(enable, wanted);
        m.req(c);
        let c = m.inside(start, &[0..=31]);
        m.req(c);
        let wide = m.zx(pages, 32);
        let from = m.zx(start, 32);
        let room = m.sub(pages_total, from);
        let c = m.within(wide, one, room);
        m.req(c);
        let c = m.le(wide, max_pages);
        m.req(c);
        m.when(apart, |m| {
            for (j, &(_, other, length)) in regions.iter().enumerate() {
                if i == j {
                    continue;
                }
                let end = m.add(other, length);
                let c = if paren {
                    let inside = m.within(start, other, end);
                    m.not(inside)
                } else {
                    let zero = m.c(9, 0);
                    let unset = m.eq(start, zero);
                    let unset = m.zx(unset, 9);
                    m.within(unset, other, end)
                };
                m.req(c);
            }
        });
    }
    let model = harness.add(m.finish());
    Box::new(move |harness, _| harness.solve(&model, &[8, 32, 0]).map(drop))
}

/// Sums of random-size arrays.
///
/// ```systemverilog
/// rand int unsigned transfer_lengths[];
/// rand int main_program_instr_cnt, sub_program_instr_cnt[];
/// transfer_lengths.size() == num_transfers;
/// transfer_lengths.sum() == num_data_total;
/// foreach (transfer_lengths[i])
///   transfer_lengths[i] inside {[min_xfer_len : num_data_total]};
/// transfer_lengths[0] > 0;  transfer_lengths[num_transfers - 1] > 0;
/// sub_program_instr_cnt.size() == num_of_sub_program;
/// main_program_instr_cnt inside {[10 : instr_cnt]};
/// foreach (sub_program_instr_cnt[i]) sub_program_instr_cnt[i] inside {[10 : instr_cnt]};
/// main_program_instr_cnt + sub_program_instr_cnt.sum() == instr_cnt;
/// ```
/// Outside: `num_transfers = 1 + it % 16`, `num_data_total = num_transfers + it % 200`,
/// `min_xfer_len = 1`, `num_of_sub_program = 5`, `instr_cnt = 10000`. The sizes
/// follow from outside values: one model for each number of transfers.
fn h07(harness: &mut Harness) -> Call {
    let models: Vec<_> = (1..=16)
        .map(|transfers| harness.add(sums(transfers).finish()))
        .collect();
    Box::new(move |harness, it| {
        let transfers = 1 + it % 16;
        let outside = [transfers + it % 200, 1, 10000];
        harness
            .solve(&models[transfers as usize - 1], &outside)
            .map(drop)
    })
}

/// The model of [`h07`] with `transfers` transfers.
fn sums(transfers: usize) -> M {
    let mut m = M::new();
    let lengths = m.vars(transfers, 32);
    let main = m.var(32);
    let subprograms = m.vars(5, 32);
    let [total, min, instructions] = [(); 3].map(|()| m.known(32));
    let sum = m.b.sum(width(32), &lengths);
    let c = m.eq(sum, total);
    m.req(c);
    for &length in &lengths {
        let c = m.within(length, min, total);
        m.req(c);
    }
    let zero = m.int(0);
    for length in [lengths[0], lengths[transfers - 1]] {
        let c = m.gt(length, zero);
        m.req(c);
    }
    let ten = m.int(10);
    for &count in [main].iter().chain(&subprograms) {
        let c = m.within_signed(count, ten, instructions);
        m.req(c);
    }
    let sum = m.b.sum(width(32), &subprograms);
    let sum = m.add(main, sum);
    let c = m.eq(sum, instructions);
    m.req(c);
    m
}

/// Timer expiry.
///
/// ```systemverilog
/// rand bit [0:0] en_timers, en_harts;
/// rand longint unsigned timer_val[1], compare_val[1][1];
/// rand int unsigned prescale[1], step[1], ticks[1];
/// |en_timers == 1'b1;  |en_harts == 1'b1;
/// solve en_harts before prescale, step;  solve prescale before ticks;
/// if (en_harts) prescale inside {[0:max_prescale]}; else prescale == 0;
/// if (en_harts) step inside {[1:max_step]}; else step == 0;
/// if (en_harts) ticks * (prescale + 1) <= max_clks_until_expiry;
/// solve en_harts, en_timers, timer_val, step, ticks before compare_val;
/// if (en_harts && en_timers) compare_val == timer_val + step * ticks;
/// ```
/// Outside: `max_prescale = 4095`, `max_step = 255`,
/// `max_clks_until_expiry = 5000` (`longint unsigned`).
fn h08(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let [timers, harts] = [(); 2].map(|()| m.var(1));
    let [timer, compare] = [(); 2].map(|()| m.var(64));
    let [prescale, step, ticks] = [(); 3].map(|()| m.var(32));
    let max_prescale = m.known(32);
    let max_step = m.known(32);
    let max_clocks = m.known(64);
    let one_1 = m.c(1, 1);
    for enable in [timers, harts] {
        let c = m.eq(enable, one_1);
        m.req(c);
    }
    m.before(&[harts], &[prescale, step]);
    m.before(&[prescale], &[ticks]);
    m.before(&[harts, timers, timer, step, ticks], &[compare]);
    let zero = m.int(0);
    let one = m.int(1);
    let one_64 = m.c(64, 1);
    let [wide_prescale, wide_step, wide_ticks] =
        [prescale, step, ticks].map(|value| m.zx(value, 64));
    m.when_else(
        harts,
        |m| {
            let c = m.within(prescale, zero, max_prescale);
            m.req(c);
            let c = m.within(step, one, max_step);
            m.req(c);
            let period = m.add(wide_prescale, one_64);
            let clocks = m.mul(wide_ticks, period);
            let c = m.le(clocks, max_clocks);
            m.req(c);
        },
        |m| {
            for value in [prescale, step] {
                let c = m.eq(value, zero);
                m.req(c);
            }
        },
    );
    let both = m.and(harts, timers);
    let product = m.mul(wide_step, wide_ticks);
    let expiry = m.add(timer, product);
    let c = m.eq(compare, expiry);
    m.when(both, |m| m.req(c));
    let model = harness.add(m.finish());
    Box::new(move |harness, _| harness.solve(&model, &[4095, 255, 5000]).map(drop))
}

/// Pattern generator counts.
///
/// ```systemverilog
/// rand bit [31:0] prediv;  rand bit [63:0] data;  rand bit [5:0] len;
/// rand bit [9:0] reps;
/// prediv dist {0 :/ 1, [1 : 'hfffe] :/ 1, 'hffff :/ 1};
/// len dist {0 :/ 1, [1 : 'he] :/ 1, 'hf :/ 1};
/// reps dist {0 :/ 1, [1 : 'h3e] :/ 1, 'h3f :/ 1};
/// (prediv+1) * (len+1) * (reps+1) <= 'h1_0000;
/// solve len before data;
/// data inside {[0 : (1 << (len + 1)) - 1]};
/// ```
/// Left out: the `dist` weights.
fn h09(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let prediv = m.var(32);
    let data = m.var(64);
    let len = m.var(6);
    let reps = m.var(10);
    for (value, most) in [(prediv, 0xffff), (len, 0xf), (reps, 0x3f)] {
        let c = m.inside(value, &[0..=most]);
        m.req(c);
    }
    let one = m.int(1);
    let wide_len = m.zx(len, 32);
    let wide_reps = m.zx(reps, 32);
    let beats = m.add(wide_len, one);
    let first = m.add(prediv, one);
    let product = m.mul(first, beats);
    let third = m.add(wide_reps, one);
    let product = m.mul(product, third);
    let limit = m.int(0x1_0000);
    let c = m.le(product, limit);
    m.req(c);
    m.before(&[len], &[data]);
    let one_64 = m.c(64, 1);
    let end = m.shl(one_64, beats);
    let most = m.sub(end, one_64);
    let c = m.le(data, most);
    m.req(c);
    let model = harness.add(m.finish());
    Box::new(move |harness, _| harness.solve(&model, &[]).map(drop))
}

/// Loop registers and bounds.
///
/// ```systemverilog
/// rand reg_t loop_cnt_reg[], loop_limit_reg[];          // 32 registers
/// rand int loop_init_val[], loop_step_val[], loop_limit_val[], num_of_instr_in_loop;
/// rand bit [2:0] num_of_nested_loop;
/// rand br_t branch_type[];   // int: C_BNEZ = 0, C_BEQZ, BEQ, BNE, BLTU, BLT, BGEU, BGE
/// solve num_of_nested_loop before the arrays;
/// foreach (loop_cnt_reg[i]) { loop_cnt_reg[i] != ZERO;
///   foreach (reserved_regs[j]) loop_cnt_reg[i] != reserved_regs[j]; }
/// foreach (loop_limit_reg[i]) foreach (reserved_regs[j])
///   loop_limit_reg[i] != reserved_regs[j];
/// unique {loop_cnt_reg, loop_limit_reg};
/// all six arrays have size num_of_nested_loop;
/// solve loop_limit_val before loop_limit_reg;
/// solve branch_type before loop_init_val, loop_step_val, loop_limit_val;
/// num_of_instr_in_loop inside {[1:25]};  num_of_nested_loop inside {[1:2]};
/// foreach (branch_type[i]) if (!disable_compressed_instr)
///   branch_type[i] inside {all 8}; else branch_type[i] inside {BEQ .. BGE};
/// foreach (loop_init_val[i]) {
///   if (branch_type[i] inside {C_BNEZ, C_BEQZ}) {
///     loop_limit_val[i] == 0;  loop_limit_reg[i] == ZERO;
///     loop_cnt_reg[i] inside {S0, S1, A0, A1, A2, A3, A4, A5};   // 8 to 15
///   } else { loop_limit_val[i] inside {[-20:20]};  loop_limit_reg[i] != ZERO; }
///   if (branch_type[i] inside {C_BNEZ, C_BEQZ, BEQ, BNE}) {
///     ((loop_limit_val[i] - loop_init_val[i]) % loop_step_val[i] == 0) &&
///     (loop_limit_val[i] != loop_init_val[i]);
///   } else if (branch_type[i] == BGE) loop_step_val[i] < 0;
///   else if (branch_type[i] == BGEU) { loop_step_val[i] < 0;  loop_init_val[i] > 0;
///     loop_step_val[i] + loop_limit_val[i] > 0; }
///   else if (branch_type[i] == BLT) loop_step_val[i] > 0;
///   else if (branch_type[i] == BLTU) { loop_step_val[i] > 0;  loop_limit_val[i] > 0; }
///   loop_init_val[i] inside {[-10:10]};  loop_step_val[i] inside {[-10:10]};
///   if (loop_init_val[i] < loop_limit_val[i]) loop_step_val[i] > 0;
///   else loop_step_val[i] < 0;
/// }
/// ```
/// Outside: `reserved_regs = {RA, SP, TP}` = {1, 2, 4},
/// `disable_compressed_instr = 0`.
/// The size is random: the scalars first, then the arrays with the model of the
/// size.
fn h10(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let nested = m.var(3);
    let instructions = m.var(32);
    let c = m.inside(instructions, &[1..=25]);
    m.req(c);
    let c = m.inside(nested, &[1..=2]);
    m.req(c);
    let scalars = harness.add(m.finish());

    let loops: Vec<_> = (1..=2)
        .map(|count| harness.add(loops(count).finish()))
        .collect();
    Box::new(move |harness, _| {
        let at = harness.solve(&scalars, &[])?;
        let count = harness.value(at) as usize;
        harness.solve(&loops[count - 1], &[1, 2, 4, 0]).map(drop)
    })
}

/// The arrays of [`h10`] with `count` elements.
fn loops(count: usize) -> M {
    let mut m = M::new();
    let counters = m.vars(count, 5);
    let limits = m.vars(count, 5);
    let init = m.vars(count, 32);
    let step = m.vars(count, 32);
    let limit = m.vars(count, 32);
    let branches: Vec<_> = (0..count).map(|_| m.var_in(32, &[0..=7])).collect();
    let reserved = [(); 3].map(|()| m.known(5));
    let disabled = m.known(1);

    let zero_5 = m.c(5, 0);
    let zero = m.int(0);
    for i in 0..count {
        let c = m.ne(counters[i], zero_5);
        m.req(c);
        for register in reserved {
            for value in [counters[i], limits[i]] {
                let c = m.ne(value, register);
                m.req(c);
            }
        }
    }
    let registers: Vec<Expr> = counters.iter().chain(&limits).copied().collect();
    let c = m.b.unique(&registers);
    m.req(c);
    m.before(&limit, &limits);
    for list in [&init, &step, &limit] {
        m.before(&branches, list);
    }
    for i in 0..count {
        let (branch, init, step, limit) = (branches[i], init[i], step[i], limit[i]);
        let all = m.inside(branch, &[0..=7]);
        let uncompressed = m.inside(branch, &[2..=7]);
        m.when_else(disabled, |m| m.req(uncompressed), |m| m.req(all));
        let short = m.inside(branch, &[0..=1]);
        m.when_else(
            short,
            |m| {
                let c = m.eq(limit, zero);
                m.req(c);
                let c = m.eq(limits[i], zero_5);
                m.req(c);
                let c = m.inside(counters[i], &[8..=15]);
                m.req(c);
            },
            |m| {
                let c = m.b.inside_signed(limit, &[-20..=20]);
                m.req(c);
                let c = m.ne(limits[i], zero_5);
                m.req(c);
            },
        );
        let exact = m.inside(branch, &[0..=3]);
        m.when_else(
            exact,
            |m| {
                let distance = m.sub(limit, init);
                let rest = m.srem(distance, step);
                let whole = m.eq(rest, zero);
                let moves = m.ne(limit, init);
                let c = m.and(whole, moves);
                m.req(c);
            },
            |m| {
                let [bltu, blt, bgeu, bge] = [4, 5, 6, 7].map(|value| {
                    let value = m.int(value);
                    m.eq(branch, value)
                });
                let down = m.slt(step, zero);
                let up = m.sgt(step, zero);
                let positive = m.sgt(init, zero);
                let sum = m.add(step, limit);
                let beyond = m.sgt(sum, zero);
                let above = m.sgt(limit, zero);
                m.when_else(
                    bge,
                    |m| m.req(down),
                    |m| {
                        m.when_else(
                            bgeu,
                            |m| {
                                for c in [down, positive, beyond] {
                                    m.req(c);
                                }
                            },
                            |m| {
                                m.when_else(
                                    blt,
                                    |m| m.req(up),
                                    |m| {
                                        m.when(bltu, |m| {
                                            m.req(up);
                                            m.req(above);
                                        });
                                    },
                                );
                            },
                        );
                    },
                );
            },
        );
        for value in [init, step] {
            let c = m.b.inside_signed(value, &[-10..=10]);
            m.req(c);
        }
        let rising = m.slt(init, limit);
        let up = m.sgt(step, zero);
        let down = m.slt(step, zero);
        m.when_else(rising, |m| m.req(up), |m| m.req(down));
    }
    m
}

/// PMP entries.
///
/// ```systemverilog
/// rand int pmp_num_regions;  rand bit allow_high_addrs;
/// rand pmp_t pmp_cfg[];   // {bit l; a_e a; bit x, w, r; bit [31:0] addr, offset;
///                         //  bit [5:0] addr_mode;}   a: OFF = 0, TOR, NA4, NAPOT
/// pmp_num_regions inside {[1:16]};  pmp_cfg.size() == pmp_num_regions;
/// allow_high_addrs dist {0 := 100 - high_addr_proportion, 1 := high_addr_proportion};
/// foreach (pmp_cfg[i]) {
///   pmp_cfg[i].addr_mode >= 0;
///   if (allow_high_addrs) pmp_cfg[i].addr_mode <= 32;
///   else pmp_cfg[i].addr_mode <= 29;
///   pmp_granularity >= 1 -> pmp_cfg[i].a != NA4;
///   if (i != 0) pmp_cfg[i].offset inside {[1 : pmp_max_offset]};
///   else pmp_cfg[i].offset == 0;
///   solve allow_high_addrs before pmp_cfg[i].addr, pmp_cfg[i].addr_mode;
///   solve pmp_cfg[i].a, pmp_cfg[i].addr_mode before pmp_cfg[i].addr;
///   if (i > 0 && pmp_cfg[i].a == TOR &&
///       (!pmp_allow_illegal_tor || pmp_cfg[i].addr_mode > 0))
///     pmp_cfg[i].addr > pmp_cfg[i-1].addr;
///   if (!allow_high_addrs) pmp_cfg[i].addr[31:29] == 0;
///   if (pmp_cfg[i].a == NAPOT) {
///     (pmp_cfg[i].addr & ((1 << pmp_cfg[i].addr_mode) - 1))
///       == ((1 << pmp_cfg[i].addr_mode) - 1);
///     if (pmp_cfg[i].addr_mode < 32) (pmp_cfg[i].addr & (1 << pmp_cfg[i].addr_mode)) == 0;
///   }
/// }
/// ```
/// Outside: `high_addr_proportion = 10`, `pmp_granularity = 0`,
/// `pmp_allow_illegal_tor = 0`, `pmp_max_offset = '1`. Left out: the `dist` weights.
/// The size is random: the number of regions first, then the entries with the model
/// of the size.
fn h11(harness: &mut Harness) -> Call {
    let mut m = M::new();
    let count = m.var(32);
    let c = m.inside(count, &[1..=16]);
    m.req(c);
    let scalars = harness.add(m.finish());

    let entries: Vec<_> = (1..=16)
        .map(|count| harness.add(pmp(count).finish()))
        .collect();
    Box::new(move |harness, _| {
        let at = harness.solve(&scalars, &[])?;
        let count = harness.value(at) as usize;
        let outside = [0, 0, 0xffff_ffff];
        harness.solve(&entries[count - 1], &outside).map(drop)
    })
}

/// The entries of [`h11`], `count` of them.
fn pmp(count: usize) -> M {
    let mut m = M::new();
    let high = m.var(1);
    let _locks = m.vars(count, 1);
    let modes = m.vars(count, 2);
    let _permissions = m.vars(count, 3);
    let addresses = m.vars(count, 32);
    let offsets = m.vars(count, 32);
    let widths = m.vars(count, 6);
    let granularity = m.known(32);
    let illegal = m.known(1);
    let max_offset = m.known(32);

    let [zero, one, mode_max, mode_short] = [0, 1, 32, 29].map(|value| m.int(value));
    let [tor, na4, napot] = [1, 2, 3].map(|value| m.c(2, value));
    let zero_top = m.c(3, 0);
    let low_only = m.not(high);
    for i in 0..count {
        let (mode, address) = (modes[i], addresses[i]);
        let napot_width = widths[i];
        let wide = m.zx(napot_width, 32);
        let c = m.ge(wide, zero);
        m.req(c);
        let most = m.b.select(high, mode_max, mode_short);
        let c = m.le(wide, most);
        m.req(c);
        let coarse = m.sle(one, granularity);
        let c = m.ne(mode, na4);
        m.when(coarse, |m| m.req(c));
        let c = if i == 0 {
            m.eq(offsets[i], zero)
        } else {
            m.within(offsets[i], one, max_offset)
        };
        m.req(c);
        m.before(&[high], &[address, napot_width]);
        m.before(&[mode, napot_width], &[address]);
        let top = m.bits(address, 31, 29);
        let below = m.eq(top, zero_top);
        if i > 0 {
            let is_tor = m.eq(mode, tor);
            let strict = m.not(illegal);
            let sized = m.gt(wide, zero);
            let checked = m.or(strict, sized);
            let guard = m.and(is_tor, checked);
            let c = m.gt(address, addresses[i - 1]);
            m.when(guard, |m| m.req(c));
        }
        m.when(low_only, |m| m.req(below));
        let is_napot = m.eq(mode, napot);
        m.when(is_napot, |m| {
            let power = m.shl(one, napot_width);
            let ones = m.sub(power, one);
            let kept = m.band(address, ones);
            let c = m.eq(kept, ones);
            m.req(c);
            let partial = m.lt(wide, mode_max);
            let edge = m.band(address, power);
            let c = m.eq(edge, zero);
            m.when(partial, |m| m.req(c));
            m.when(low_only, |m| m.req(below));
        });
    }
    m
}

/// An RRAM access.
///
/// ```systemverilog
/// rand bit [63:0] m_addr;  rand int unsigned m_size, m_region_idx;
/// rand bit m_use_default_region;
/// m_addr <= 4090 * 512;
/// 1 << m_size <= 4090 * 512 - m_addr;
/// !m_default_region_rd_en -> !m_use_default_region;
/// if (m_use_default_region) {
///   foreach (m_region_start_addrs[i])
///     !m_region_en[i] || m_region_start_addrs[i] + m_region_byte_sizes[i] <= m_addr ||
///     m_addr + (1 << m_size) <= m_region_start_addrs[i];
///   m_region_idx == 0;
/// } else {
///   m_region_idx < 10;
///   m_region_en[m_region_idx];  m_region_rd_en[m_region_idx];
///   m_region_start_addrs[m_region_idx] <= m_addr;
///   m_addr + (1 << m_size) <=
///     m_region_start_addrs[m_region_idx] + m_region_byte_sizes[m_region_idx];
/// }
/// m_size <= 2;  ~|(m_addr & ((1 << m_size) - 1));
/// ```
/// Outside: for region `r`, `m_region_en = r % 3 != it % 3`,
/// `m_region_rd_en = r % 4 != it % 4`, start `r * 'h8000 + (it % 16) * 512`, size
/// `512 * (1 + (it + r) % 32)`; `m_default_region_rd_en = 1`.
/// The arrays of outside values are one variable per element, and an element at a
/// random index is a chain of `?:`, as a table holds constants only. `h12table`
/// has a model for each of the 96 states of the testbench instead, with the
/// elements as constants in tables.
fn h12(harness: &mut Harness) -> Call {
    let model = harness.add(rram(None).finish());
    let mut outside = Vec::with_capacity(41);
    Box::new(move |harness, it| {
        outside.clear();
        outside.extend((0..4).flat_map(|array| (0..10).map(move |r| region(array, r, it))));
        outside.push(1);
        harness.solve(&model, &outside).map(drop)
    })
}

fn h12_table(harness: &mut Harness) -> Call {
    let models: Vec<_> = (0..96)
        .map(|it| harness.add(rram(Some(it)).finish()))
        .collect();
    Box::new(move |harness, it| harness.solve(&models[(it % 96) as usize], &[1]).map(drop))
}

/// Element `r` of `m_region_en`, `m_region_rd_en`, `m_region_start_addrs` or
/// `m_region_byte_sizes`, as `array` counts them, in the testbench's `it`th call.
fn region(array: usize, r: u64, it: u64) -> u64 {
    match array {
        0 => u64::from(r % 3 != it % 3),
        1 => u64::from(r % 4 != it % 4),
        2 => r * 0x8000 + (it % 16) * 512,
        _ => 512 * (1 + (it + r) % 32),
    }
}

/// The model of [`h12`], with the elements of the arrays given in each call, or
/// those of the testbench's `state`th call as constants.
fn rram(state: Option<u64>) -> M {
    let mut m = M::new();
    let addr = m.var(64);
    let size = m.var(32);
    let index = m.var(32);
    let default = m.var(1);
    let [enabled, readable, starts, lengths] =
        [(0, 1), (1, 1), (2, 64), (3, 64)].map(|(array, bits)| {
            (0..10)
                .map(|r| match state {
                    Some(it) => m.c(bits, region(array, r, it)),
                    None => m.known(bits),
                })
                .collect::<Vec<_>>()
        });
    let default_readable = m.known(1);

    let end = m.c(64, 4090 * 512);
    let one = m.c(64, 1);
    let c = m.le(addr, end);
    m.req(c);
    let bytes = m.shl(one, size);
    let room = m.sub(end, addr);
    let c = m.le(bytes, room);
    m.req(c);
    let unreadable = m.not(default_readable);
    let other = m.not(default);
    m.when(unreadable, |m| m.req(other));
    let limit = m.add(addr, bytes);
    m.when_else(
        default,
        |m| {
            for i in 0..10 {
                let off = m.not(enabled[i]);
                let region_end = m.add(starts[i], lengths[i]);
                let after = m.le(region_end, addr);
                let before = m.le(limit, starts[i]);
                let c = m.any(&[off, after, before]);
                m.req(c);
            }
            let zero = m.int(0);
            let c = m.eq(index, zero);
            m.req(c);
        },
        |m| {
            let ten = m.int(10);
            let c = m.lt(index, ten);
            m.req(c);
            let lists = [(&enabled, 1), (&readable, 1), (&starts, 64), (&lengths, 64)];
            let [enabled, readable, start, length] = [0, 1, 2, 3].map(|array| {
                let (list, bits) = lists[array];
                match state {
                    Some(it) => {
                        let entries: Vec<u64> = (0..10).map(|r| region(array, r, it)).collect();
                        m.b.table(index, width(bits), &entries)
                    }
                    None => element(m, list, index),
                }
            });
            m.req(enabled);
            m.req(readable);
            let c = m.le(start, addr);
            m.req(c);
            let region_end = m.add(start, length);
            let c = m.le(limit, region_end);
            m.req(c);
        },
    );
    let two = m.int(2);
    let c = m.le(size, two);
    m.req(c);
    let below = m.sub(bytes, one);
    let unaligned = m.band(addr, below);
    let zero = m.c(64, 0);
    let c = m.eq(unaligned, zero);
    m.req(c);
    m
}

/// `list[index]`, the last element if the index is out of range.
fn element(m: &mut M, list: &[Expr], index: Expr) -> Expr {
    let (&last, rest) = list.split_last().expect("an element");
    rest.iter()
        .enumerate()
        .rev()
        .fold(last, |other, (i, &each)| {
            let number = m.int(i as u64);
            let here = m.eq(index, number);
            m.b.select(here, each, other)
        })
}
