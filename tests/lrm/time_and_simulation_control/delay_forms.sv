// Every kind of delay is scaled and rounded by the module it is written in.
`timescale 10ns / 1ns
module child(input logic a,
             output wire y_assign,
             output wire y_gate,
             output logic q_nonblocking = 0,
             output logic q_blocking = 0);
  assign #1.66 y_assign = a;
  buf #2.26 g(y_gate, a);
  always @(posedge a) q_nonblocking <= #3.26 1;
  always @(posedge a) q_blocking = #4.16 1;
endmodule

`timescale 1ps / 1ps
module top;
  logic a = 0;
  wire w1, w2, w3, w4;
  child u(a, w1, w2, w3, w4);
  initial #100000 a = 1;
  always @(posedge w1) $display("continuous assignment %0d", $time);
  always @(posedge w2) $display("gate %0d", $time);
  always @(posedge w3) $display("nonblocking assignment %0d", $time);
  always @(posedge w4) $display("blocking assignment %0d", $time);
endmodule
