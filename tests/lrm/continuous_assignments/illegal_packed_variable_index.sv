// A bit-select of a packed variable on the left-hand side must be constant.
module top;
  logic a;
  int i;
  logic [3:0] v;
  assign v[i] = a;
endmodule
