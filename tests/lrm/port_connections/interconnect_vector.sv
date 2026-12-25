// 6.6.8, 23.3.3.7.1: selects of an interconnect vector can be connected to
// different ports, each merging with its own bits.
module drive(input [1:0] i, output wire [1:0] o);
  assign o = i;
endmodule

module sink(input wire [3:0] p);
endmodule

module top;
  interconnect [3:0] n;
  drive hi(2'b10, n[3:2]);
  drive lo(2'b11, n[1:0]);
  sink s(n);

  initial #1 $display("%b", s.p);
endmodule
