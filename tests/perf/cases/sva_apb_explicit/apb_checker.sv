// Same checker as ../sva_apb/apb_checker.sv, but with an explicit disable iff (!presetn) on every assert and cover and no `default disable iff`. Attached to apb_slave with `bind` (tb_apb.sv).
// Every protocol property is an `assert property` whose `else` branch counts failures; a
// `cover property` on the same antecedent-and-consequent sequence counts the attempts that match
// non-vacuously, which is the pass count the testbench's model (ref.py) predicts. The one assert
// with a pass action (a_known) has no antecedent, so every attempt is a non-vacuous success and
// its pass counter equals the number of sampled ticks.
module apb_checker (
    input logic        pclk,
    input logic        presetn,
    input logic        psel,
    input logic        penable,
    input logic        pwrite,
    input logic [7:0]  paddr,
    input logic [31:0] pwdata,
    input logic        pready,
    input logic        pslverr,
    input logic [31:0] prdata
);
  default clocking cb @(posedge pclk);
  endclocking

  int unsigned c_ticks, c_setup, c_stable, c_penable, c_rose, c_fell, c_err, c_bound;
  int unsigned c_ctrl, c_data, c_scratch, c_status, c_unmapped;
  int unsigned f_total;

  // A transfer's setup tick is followed by its access tick.
  sequence s_setup_access;
    (psel && !penable) ##1 (psel && penable);
  endsequence
  property p_setup_access;
    (psel && !penable) |=> (psel && penable);
  endproperty
  a_setup: assert property (disable iff (!presetn) p_setup_access) else f_total++;
  c_setup_p: cover property (disable iff (!presetn) s_setup_access) c_setup++;

  // While the slave inserts wait states the master holds the transfer.
  sequence s_hold;
    (psel && penable && !pready) ##1 ($stable(paddr) && $stable(pwrite) && $stable(pwdata) && penable);
  endsequence
  property p_stable_wait;
    (psel && penable && !pready) |=> ($stable(paddr) && $stable(pwrite) && $stable(pwdata) && penable);
  endproperty
  a_stable: assert property (disable iff (!presetn) p_stable_wait) else f_total++;
  c_stable_p: cover property (disable iff (!presetn) s_hold) c_stable++;

  // penable is only legal inside a transfer.
  property p_penable_psel;
    penable |-> psel;
  endproperty
  a_penable: assert property (disable iff (!presetn) p_penable_psel) else f_total++;
  c_penable_p: cover property (disable iff (!presetn) penable && psel) c_penable++;

  // A burst of transfers starts in a setup tick ($rose) and ends with both selects falling together.
  property p_rose;
    $rose(psel) |-> !penable;
  endproperty
  a_rose: assert property (disable iff (!presetn) p_rose) else f_total++;
  c_rose_p: cover property (disable iff (!presetn) $rose(psel) && !penable) c_rose++;

  property p_fell;
    $fell(psel) |-> $fell(penable);
  endproperty
  a_fell: assert property (disable iff (!presetn) p_fell) else f_total++;
  c_fell_p: cover property (disable iff (!presetn) $fell(psel) && $fell(penable)) c_fell++;

  // pslverr is only valid in the last tick of a transfer.
  property p_err_ready;
    pslverr |-> (psel && penable && pready);
  endproperty
  a_err: assert property (disable iff (!presetn) p_err_ready) else f_total++;
  c_err_p: cover property (disable iff (!presetn) pslverr && psel && penable && pready) c_err++;

  // At most two wait states: pready within three access ticks, the select held throughout.
  sequence s_bound;
    $rose(penable) ##0 (psel throughout (##[0:2] pready));
  endsequence
  property p_wait_bound;
    $rose(penable) |-> (psel throughout (##[0:2] pready));
  endproperty
  a_bound: assert property (disable iff (!presetn) p_wait_bound) else f_total++;
  c_bound_p: cover property (disable iff (!presetn) s_bound) c_bound++;

  // The latency of each register, from its setup tick: ##n and consecutive repetition.
  wire setup = psel && !penable;
  property p_ctrl;
    (setup && paddr == 8'h00) |=> (penable && pready);
  endproperty
  a_ctrl: assert property (disable iff (!presetn) p_ctrl) else f_total++;
  c_ctrl_p: cover property (disable iff (!presetn) (setup && paddr == 8'h00) ##1 (penable && pready)) c_ctrl++;

  property p_data;
    (setup && paddr == 8'h04) |-> ##1 (penable && !pready) ##1 (penable && pready);
  endproperty
  a_data: assert property (disable iff (!presetn) p_data) else f_total++;
  c_data_p: cover property (disable iff (!presetn) (setup && paddr == 8'h04) ##1 (penable && !pready) ##1 (penable && pready)) c_data++;

  property p_scratch;
    (setup && paddr == 8'h0C) |-> ##1 (penable && !pready) [*2] ##1 (penable && pready);
  endproperty
  a_scratch: assert property (disable iff (!presetn) p_scratch) else f_total++;
  c_scratch_p: cover property (disable iff (!presetn) (setup && paddr == 8'h0C) ##1 (penable && !pready) [*2] ##1 (penable && pready)) c_scratch++;

  property p_status;
    (setup && paddr == 8'h08) |=> (penable && pready);
  endproperty
  a_status: assert property (disable iff (!presetn) p_status) else f_total++;
  c_status_p: cover property (disable iff (!presetn) (setup && paddr == 8'h08) ##1 (penable && pready)) c_status++;

  property p_unmapped;
    (setup && paddr >= 8'h10) |=> (penable && pready && pslverr);
  endproperty
  a_unmapped: assert property (disable iff (!presetn) p_unmapped) else f_total++;
  c_unmapped_p: cover property (disable iff (!presetn) (setup && paddr >= 8'h10) ##1 (penable && pready && pslverr)) c_unmapped++;

  // No antecedent: succeeds on every sampled tick outside reset, so its pass counter is the tick count.
  a_known: assert property (disable iff (!presetn) !$isunknown({psel, penable, pready, pslverr})) c_ticks++; else f_total++;

  final
    $display("APB_SVA ticks=%0d setup=%0d stable=%0d penable=%0d rose=%0d fell=%0d err=%0d bound=%0d ctrl=%0d data=%0d scratch=%0d status=%0d unmapped=%0d fail=%0d",
             c_ticks, c_setup, c_stable, c_penable, c_rose, c_fell, c_err, c_bound, c_ctrl, c_data, c_scratch,
             c_status, c_unmapped, f_total);
endmodule
