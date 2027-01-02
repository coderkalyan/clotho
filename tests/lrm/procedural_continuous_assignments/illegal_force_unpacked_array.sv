// 6.4, 10.6.2: an unpacked array is not a singular variable.
module top;
  logic [7:0] m [2];
  initial force m = '{8'hff, 8'hff}; // illegal
endmodule
