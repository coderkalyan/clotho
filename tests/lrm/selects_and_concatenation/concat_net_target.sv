// 10.2 (Table 10-1): a continuous assignment can drive a concatenation of
// selects of one net, and drives only the bits selected.
module t;
  logic [3:0] a = 4'd15;
  logic [3:0] b = 4'd7;
  wire  [7:0] w;
  assign {w[0], w[7:4]} = a + b;
  initial #1 $display("%b", w);
endmodule
