// A clocking block cannot be declared in a package.
package p;
  bit clk = 0;
  clocking cb @(posedge clk); endclocking
endpackage

module top;
  initial #10 p::clk = 1;
endmodule
