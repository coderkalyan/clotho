// 14.12: a default clocking in a generate block applies to the whole module, unlike a default
// disable iff. The one in the branch that is not instantiated does not count.
module t;
  localparam bit NEG = 1;
  bit clk, low;
  if (NEG) begin : g
    default clocking cb @(negedge clk); endclocking
  end else begin : h
    default clocking cb @(posedge clk); endclocking
  end
  a1: assert property (low) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
