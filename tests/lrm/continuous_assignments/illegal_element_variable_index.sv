// Ruling on 10.2 (Table 10-1): the index of an array element on the left-hand side is constant.
module top;
  logic m [2];
  int i;
  logic a;
  assign m[i] = a;
endmodule
