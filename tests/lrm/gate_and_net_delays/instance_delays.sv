// 28.16, 3.14.1: each instance has its own net delay and pending change, in the time unit
// of the module that declares the net.
`timescale 1ns/1ps
module child #(parameter D = 1) (input wire d);
  wire #D w;
  assign w = d;
  always @(w) if ($time >= 100) $display("%0d ns: D=%0d w=%b", $time, D, w);
endmodule

`timescale 1ps/1ps
module top;
  logic a = 0;
  child #(.D(5)) u5(.d(a));
  child #(.D(2)) u2(.d(a));
  initial begin
    #100000 a = 1;
    #10000 $finish;
  end
endmodule
