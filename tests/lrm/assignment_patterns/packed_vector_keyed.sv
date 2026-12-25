// 10.9: index keys and default address the bits of an integer.
module top;
  integer i = '{31:1, 23:1, 15:1, 8:1, default:0};
  initial $display("%h", i);
endmodule
