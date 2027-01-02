// A gate driving a variable keeps its separate rise and fall delays in an
// instance that is not forced, beside one that is.
module gated(input logic a);
  logic y;
  buf #(3, 7) g(y, a);
endmodule

module top;
  logic a;
  gated u1(a);
  gated u2(a);
  always @(u2.y) $display("%0d u2=%b", $time, u2.y);
  initial begin
    a = 0;
    #10 force u1.y = 1;
    #10 a = 1;
    #10 a = 0;
    #15 release u1.y;
    #10 $finish;
  end
endmodule
