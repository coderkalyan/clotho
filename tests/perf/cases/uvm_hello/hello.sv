// Hello-world UVM: one test that raises an objection, prints through uvm_info, ticks the
// progress marker 1000 times (one tick per time unit) and drops the objection. Almost all of
// the cost is compiling the UVM library; the simulation is a few thousand events.
`include "uvm_macros.svh"

interface tick_if;
  logic tick = 1'b0;
endinterface

package hello_pkg;
  import uvm_pkg::*;
  `include "uvm_macros.svh"

  class hello_test extends uvm_test;
    `uvm_component_utils(hello_test)
    virtual tick_if tk;

    function new(string name, uvm_component parent);
      super.new(name, parent);
    endfunction

    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      if (!uvm_config_db#(virtual tick_if)::get(this, "", "tick_vif", tk))
        `uvm_fatal("NOVIF", "tick_vif not set")
    endfunction

    task run_phase(uvm_phase phase);
      phase.raise_objection(this);
      `uvm_info("HELLO", "hello", UVM_LOW)
      for (int i = 0; i < 1000; i++) begin
        tk.tick = ~tk.tick;  // one flip per time step: the marker's unit
        #1;
      end
      phase.drop_objection(this);
    endtask
  endclass
endpackage

module hello_top;
  import uvm_pkg::*;
  import hello_pkg::*;

  tick_if tk ();
`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tk.tick));
`endif

  initial begin
    uvm_config_db#(virtual tick_if)::set(null, "uvm_test_top", "tick_vif", tk);
    run_test("hello_test");
  end
endmodule
