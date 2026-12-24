// A bit-select of a net on the left-hand side must be constant.
module top;
  logic a;
  int i;
  wire [3:0] w;
  assign w[i] = a;
endmodule
