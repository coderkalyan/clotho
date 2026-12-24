// The name may also be repeated at the end of these other constructs.
package p;
  localparam int K = 1;
endpackage : p

interface ifc;
endinterface : ifc

module m;
  ifc i0();
  class c;
  endclass : c
  task t;
    $display("task");
  endtask : t
  function int f();
    return 2;
  endfunction : f
  if (1) begin : g
    int v = 3;
  end : g
  initial begin
    t();
    $display("%0d %0d %0d", p::K, f(), g.v);
  end
endmodule : m
