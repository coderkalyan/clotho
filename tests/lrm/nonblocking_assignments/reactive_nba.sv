// 4.4.2.8, 4.5: a nonblocking assignment in a program updates in Re-NBA: after
// Re-Inactive, and before any design process that the program woke runs in Active.
module top;
  logic b = 1'b0;
  logic x = 1'b0;
  logic seen = 1'b0;

  always @(b) $display("design t=%0d b=%b", $time, b);
  always @(x) seen = b;

  program p;
    initial begin
      #1 x = 1'b1;
      b <= 1'b1;
      #0 $display("after #0 b=%b", b);
      #1 $display("later b=%b seen=%b", b, seen);
    end
  endprogram
endmodule
