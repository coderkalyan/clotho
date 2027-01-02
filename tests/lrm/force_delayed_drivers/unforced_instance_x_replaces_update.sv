// An instance that is not forced, beside one that is. The operand becomes x
// while an update to 1 is in flight; x differs from 1, so the 1 never appears.
module dly(input logic a);
  logic v;
  assign #5 v = a;
endmodule

module top;
  logic a;
  dly u1(a);
  dly u2(a);
  always @(u2.v) $display("%0d u2=%b", $time, u2.v);
  initial begin
    a = 0;
    #15 force u1.v = 1;
    #5  a = 1;
    #2  a = 1'bx;
    #18 release u1.v;
    #10 $finish;
  end
endmodule
