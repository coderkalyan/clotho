// A clocking block cannot be declared outside all other declarations.
bit clk = 0;
clocking cb @(posedge clk); endclocking

module top;
  initial #10 clk = 1;
endmodule
