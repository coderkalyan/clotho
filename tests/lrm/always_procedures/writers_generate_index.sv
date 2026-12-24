// 9.2.2.2, 11.5.3, 27.4: within a generate block the genvar is a constant, so
// each y[g] is its own longest static prefix.
module top;
  logic [3:0] a = 4'b1010;
  logic [3:0] y;

  for (genvar g = 0; g < 4; g++) begin : gen
    always_comb y[g] = ~a[g];
  end

  initial #1 $display("y=%b", y);
endmodule
