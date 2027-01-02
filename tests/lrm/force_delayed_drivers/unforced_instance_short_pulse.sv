// An instance that is not forced, beside one that is. A pulse shorter than the
// delay does not appear, and a later change replaces the update in flight.
module dly(input logic [7:0] a);
  logic [7:0] v;
  assign #5 v = a;
endmodule

module top;
  logic [7:0] a;
  dly u1(a);
  dly u2(a);
  always @(u2.v) $display("%0d u2=%h", $time, u2.v);
  initial begin
    a = 8'h00;
    #15 force u1.v = 8'hff;
    #5  a = 8'h01;
    #2  a = 8'h00;
    #8  a = 8'h02;
    #3  a = 8'h03;
    #17 release u1.v;
    #10 $finish;
  end
endmodule
