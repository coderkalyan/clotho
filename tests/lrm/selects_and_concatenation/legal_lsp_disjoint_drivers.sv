// 11.5.3, 9.2.2.2, 6.5: processes can drive one variable when the longest
// static prefixes do not overlap. A genvar is constant, so y[g] is static.
module t;
  logic [3:0] a = 4'h6;
  int         i = 6;
  logic [7:0] y;
  logic [7:0] v;
  for (genvar g = 4; g < 8; g++) begin : high
    always_comb y[g] = a[g-4];
  end
  always_comb y[3:0] = a;
  assign v[3:0] = a; initial v[6] = 1'b1;
  initial #1 $display("%h %b", y, v);
endmodule
