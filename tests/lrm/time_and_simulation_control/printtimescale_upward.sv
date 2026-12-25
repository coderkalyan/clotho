// The argument of $printtimescale may name a module above the caller (20.4.2, 23.8).
`timescale 1us / 1ns
module sub;
  initial $printtimescale(top);
endmodule

`timescale 1ns / 1ps
module top;
  sub u1();
endmodule
