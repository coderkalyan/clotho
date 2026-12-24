// Ruling on 6.24.1 with 11.4.14: a size cast needs an integral value and names no type, so it takes no stream.
module top;
  int a;
  int r;
  initial r = 32'({>>{a}});
endmodule
