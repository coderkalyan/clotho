// The members of every C struct of the runtime that generated code reads, writes or defines a
// constant of. rt_types::mirror builds the LLVM struct from this list and checks the list against
// the C struct, and rt_types::field_index finds a member's place in it.

#pragma once

#include "ir/llvm/RuntimeTypes.h"
#include "runtime/Coverage.h"
#include "runtime/Gc.h"
#include "runtime/Runtime.h"
#include "runtime/Trace.h"

namespace clotho::ir::backend::rt_types {

template<>
struct Members<rt_arg> : MemberList<&rt_arg::width, &rt_arg::flags, &rt_arg::val, &rt_arg::xz, &rt_arg::z> {};

template<>
struct Members<rt_ref_witness> : MemberList<&rt_ref_witness::epoch, &rt_ref_witness::expect> {};

template<>
struct Members<rt_container_name> : MemberList<&rt_container_name::epoch, &rt_container_name::name> {};

template<>
struct Members<rt_fmt_dyn> : MemberList<&rt_fmt_dyn::time_mul, &rt_fmt_dyn::site> {};

template<>
struct Members<rt_scan_arg>
  : MemberList<&rt_scan_arg::mm,
               &rt_scan_arg::z,
               &rt_scan_arg::width,
               &rt_scan_arg::flags,
               &rt_scan_arg::str,
               &rt_scan_arg::site> {};

template<>
struct Members<rt_elem_ops>
  : MemberList<&rt_elem_ops::kind,
               &rt_elem_ops::nleaves,
               &rt_elem_ops::stride,
               &rt_elem_ops::proto,
               &rt_elem_ops::inner,
               &rt_elem_ops::leaves,
               &rt_elem_ops::nhandles,
               &rt_elem_ops::nkeyshape,
               &rt_elem_ops::handles,
               &rt_elem_ops::keyshape,
               &rt_elem_ops::copy,
               &rt_elem_ops::destroy,
               &rt_elem_ops::bound> {};

template<>
struct Members<rt_elem_leaf> : MemberList<&rt_elem_leaf::offset, &rt_elem_leaf::ops> {};

template<>
struct Members<rt_key_field>
  : MemberList<&rt_key_field::kind,
               &rt_key_field::width,
               &rt_key_field::word,
               &rt_key_field::z_off,
               &rt_key_field::four_state,
               &rt_key_field::is_signed,
               &rt_key_field::offset,
               &rt_key_field::count,
               &rt_key_field::stride,
               &rt_key_field::inner,
               &rt_key_field::ops,
               &rt_key_field::bound> {};

template<>
struct Members<rt_key_table>
  : MemberList<&rt_key_table::encode, &rt_key_table::fields, &rt_key_table::nfields, &rt_key_table::fixed_bytes> {};

template<>
struct Members<rt_dynarr> : MemberList<&rt_dynarr::data, &rt_dynarr::len, &rt_dynarr::epoch> {};

template<>
struct Members<rt_queue>
  : MemberList<&rt_queue::base, &rt_queue::head, &rt_queue::len, &rt_queue::cap, &rt_queue::epoch> {};

template<>
struct Members<rt_assoc> : MemberList<&rt_assoc::impl, &rt_assoc::epoch> {};

template<>
struct Members<rt_svopen>
  : MemberList<&rt_svopen::data,
               &rt_svopen::left,
               &rt_svopen::right,
               &rt_svopen::nelem,
               &rt_svopen::elem_bytes,
               &rt_svopen::elem_width,
               &rt_svopen::is_logic> {};

template<>
struct Members<rt_gc_map>
  : MemberList<&rt_gc_map::size,
               &rt_gc_map::nhandles,
               &rt_gc_map::nleaves,
               &rt_gc_map::handles,
               &rt_gc_map::leaves,
               &rt_gc_map::finalize,
               &rt_gc_map::weak_referent,
               &rt_gc_map::weak_notify,
               &rt_gc_map::weak_shared> {};

template<>
struct Members<rt_gc_roots>
  : MemberList<&rt_gc_roots::base,
               &rt_gc_roots::nhandles,
               &rt_gc_roots::bytes,
               &rt_gc_roots::offsets,
               &rt_gc_roots::cards,
               &rt_gc_roots::flags,
               &rt_gc_roots::ncontainers,
               &rt_gc_roots::reserved,
               &rt_gc_roots::containers> {};

template<>
struct Members<rt_gc_container>
  : MemberList<&rt_gc_container::offset, &rt_gc_container::kind, &rt_gc_container::flag, &rt_gc_container::ops> {};

template<>
struct Members<rt_gc_frame>
  : MemberList<&rt_gc_frame::prev,
               &rt_gc_frame::next,
               &rt_gc_frame::base,
               &rt_gc_frame::bytes,
               &rt_gc_frame::ran,
               &rt_gc_frame::open> {};

template<>
struct Members<rt_gc_mutator>
  : MemberList<&rt_gc_mutator::cursor,
               &rt_gc_mutator::limit,
               &rt_gc_mutator::budget_left,
               &rt_gc_mutator::reserved,
               &rt_gc_mutator::request,
               &rt_gc_mutator::frames_head> {};

template<>
struct Members<rt_gc_config>
  : MemberList<&rt_gc_config::nursery_bytes,
               &rt_gc_config::heap_bytes_max,
               &rt_gc_config::stress,
               &rt_gc_config::stats,
               &rt_gc_config::map_vptr_offset,
               &rt_gc_config::request_offset,
               &rt_gc_config::mutator_bytes,
               &rt_gc_config::full_every,
               &rt_gc_config::reserved> {};

template<>
struct Members<rt_cover_range> : MemberList<&rt_cover_range::lo, &rt_cover_range::hi> {};

template<>
struct Members<rt_cover_bin>
  : MemberList<&rt_cover_bin::name, &rt_cover_bin::kind, &rt_cover_bin::nranges, &rt_cover_bin::ranges> {};

template<>
struct Members<rt_cover_point>
  : MemberList<&rt_cover_point::name,
               &rt_cover_point::banner,
               &rt_cover_point::nbins,
               &rt_cover_point::bins,
               &rt_cover_point::weight,
               &rt_cover_point::goal,
               &rt_cover_point::at_least,
               &rt_cover_point::is_auto,
               &rt_cover_point::auto_total,
               &rt_cover_point::is_signed,
               &rt_cover_point::inst_comment,
               &rt_cover_point::type_comment,
               &rt_cover_point::type_weight,
               &rt_cover_point::type_goal> {};

template<>
struct Members<rt_cover_type>
  : MemberList<&rt_cover_type::name,
               &rt_cover_type::banner,
               &rt_cover_type::npoints,
               &rt_cover_type::points,
               &rt_cover_type::weight,
               &rt_cover_type::type_weight,
               &rt_cover_type::goal,
               &rt_cover_type::per_instance,
               &rt_cover_type::at_least,
               &rt_cover_type::inst_name,
               &rt_cover_type::inst_comment,
               &rt_cover_type::type_comment,
               &rt_cover_type::type_goal> {};

template<>
struct Members<rt_cover_config>
  : MemberList<&rt_cover_config::types,
               &rt_cover_config::ntypes,
               &rt_cover_config::sizeof_type,
               &rt_cover_config::sizeof_point,
               &rt_cover_config::sizeof_bin,
               &rt_cover_config::sizeof_range,
               &rt_cover_config::report_path> {};

template<>
struct Members<rt_timer> : MemberList<&rt_timer::next, &rt_timer::on_expire> {};

template<>
struct Members<rt_intra_rec>
  : MemberList<&rt_intra_rec::timer,
               &rt_intra_rec::idx,
               &rt_intra_rec::seq,
               &rt_intra_rec::count,
               &rt_intra_rec::epoch> {};

template<>
struct Members<rt_event>
  : MemberList<&rt_event::vptr,
               &rt_event::last_trig,
               &rt_event::waiters,
               &rt_event::next_pend,
               &rt_event::vcd,
               &rt_event::trig,
               &rt_event::pending> {};

template<>
struct Members<rt_proc>
  : MemberList<&rt_proc::ctl,
               &rt_proc::refs,
               &rt_proc::acts,
               &rt_proc::waiters,
               &rt_proc::rng,
               &rt_proc::join_rec,
               &rt_proc::obj,
               &rt_proc::parent,
               &rt_proc::first_child,
               &rt_proc::next_sib,
               &rt_proc::prev_sib,
               &rt_proc::next_marked> {};

template<>
struct Members<rt_design> : MemberList<&rt_design::tick_fs, &rt_design::system_access, &rt_design::top> {};

template<>
struct Members<rt_trace_control> : MemberList<&rt_trace_control::where, &rt_trace_control::kind> {};

template<>
struct Members<rt_trace_shape>
  : MemberList<&rt_trace_shape::width,
               &rt_trace_shape::bits0,
               &rt_trace_shape::bits1,
               &rt_trace_shape::z_off,
               &rt_trace_shape::stride,
               &rt_trace_shape::count> {};

template<>
struct Members<rt_trace_change_site>
  : MemberList<&rt_trace_change_site::where, &rt_trace_change_site::name, &rt_trace_change_site::path> {};

template<>
struct Members<rt_trace_entry>
  : MemberList<&rt_trace_entry::x, &rt_trace_entry::name, &rt_trace_entry::edge, &rt_trace_entry::shape> {};

template<>
struct Members<rt_trace_nba_site>
  : MemberList<&rt_trace_nba_site::where,
               &rt_trace_nba_site::name,
               &rt_trace_nba_site::flags,
               &rt_trace_nba_site::bits0,
               &rt_trace_nba_site::bits1> {};

template<>
struct Members<rt_vcd_row>
  : MemberList<&rt_vcd_row::kind,
               &rt_vcd_row::name_len,
               &rt_vcd_row::name,
               &rt_vcd_row::width,
               &rt_vcd_row::flags,
               &rt_vcd_row::mm,
               &rt_vcd_row::z,
               &rt_vcd_row::count,
               &rt_vcd_row::stride,
               &rt_vcd_row::left,
               &rt_vcd_row::right,
               &rt_vcd_row::index> {};

template<>
struct Members<rt_loc>
  : MemberList<&rt_loc::where, &rt_loc::line, &rt_loc::line_no, &rt_loc::column, &rt_loc::end_column> {};

template<>
struct Members<rt_bounds_site>
  : MemberList<&rt_bounds_site::index,
               &rt_bounds_site::access,
               &rt_bounds_site::name,
               &rt_bounds_site::what,
               &rt_bounds_site::left,
               &rt_bounds_site::right,
               &rt_bounds_site::width> {};

template<>
struct Members<rt_null_site> : MemberList<&rt_null_site::loc, &rt_null_site::kind> {};

template<>
struct Members<rt_ref_site> : MemberList<&rt_ref_site::loc, &rt_ref_site::formal> {};

template<>
struct Members<rt_tagged_site>
  : MemberList<&rt_tagged_site::loc,
               &rt_tagged_site::member,
               &rt_tagged_site::names,
               &rt_tagged_site::name_lens,
               &rt_tagged_site::count,
               &rt_tagged_site::is_write> {};

template<>
struct Members<rt_alloc_site> : MemberList<&rt_alloc_site::loc, &rt_alloc_site::what, &rt_alloc_site::name> {};

} // namespace clotho::ir::backend::rt_types
