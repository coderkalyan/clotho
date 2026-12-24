// 9.2.2.2: the two part-selects differ but overlap in v[1].
module top;
  logic [1:0] a, b;
  logic [2:0] v; always_comb v[1:0] = a; always_comb v[2:1] = b;
endmodule
