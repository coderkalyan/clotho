// 11.4.14.2: a slice_size is a constant expression or a type, never a variable.
module top;
  int n = 8;
  logic [31:0] a;
  logic [31:0] r;
  initial r = {<<n{a}};
endmodule
