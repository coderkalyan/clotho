// An instance that is not forced, beside one that is. A second operand change
// that leaves the right-hand side equal to the scheduled value does not
// postpone the update in flight.
module dly(input logic a, input logic b);
  logic v;
  assign #5 v = a | b;
endmodule

module top;
  logic a, b;
  dly u1(a, b);
  dly u2(a, b);
  always @(u2.v) $display("%0d u2=%b", $time, u2.v);
  initial begin
    a = 0;
    b = 0;
    #15 force u1.v = 1'bx;
    #5  a = 1;
    #2  b = 1;
    #18 release u1.v;
    #10 $finish;
  end
endmodule
