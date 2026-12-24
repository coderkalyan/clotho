// 16.14: an assertion on package variables, placed in a module.
package pkg;
  bit clk, a;
endpackage

module top;
  assert property (@(posedge pkg::clk) pkg::a) $display("%0d pass", $time); else $display("%0d fail", $time);

  initial begin
    pkg::a = 1;
    #5 pkg::clk = 1;
    #5 pkg::clk = 0;
  end
endmodule
