// Ruling on 6.24.1 with 11.4.14: a cast to a type narrower than the stream is an error, as the assignment is.
module top;
  logic [15:0] w;
  byte r;
  initial r = byte'({>>{w}});
endmodule
