// 11.4.14.2: a slice_size of zero is an error with >> too, although >> makes no use of the size.
module top;
  logic [31:0] a;
  logic [31:0] r;
  initial r = {>>0{a}};
endmodule
