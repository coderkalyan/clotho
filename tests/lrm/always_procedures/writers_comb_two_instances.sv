// 9.2.2.2, 27.4: each instance of the generate block has its own always_comb, so
// one always_comb in the source is two processes that assign y.
module top;
  logic [1:0] a;
  logic y; for (genvar g = 0; g < 2; g++) begin always_comb y = a[g]; end
endmodule
