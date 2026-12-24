// 16.14: a package is not among the places where a concurrent assertion may be specified.
package pkg;
  bit clk, a;
  assert property (@(posedge clk) a) $display("%0d pass", $time); else $display("%0d fail", $time);
endpackage

module top;
  initial begin
    pkg::a = 1;
    #5 pkg::clk = 1;
    #5 pkg::clk = 0;
  end
endmodule
