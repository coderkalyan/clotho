// The right-hand side reads the variable itself. While forced, it reads the
// forced value, so forcing 0 clears this latch and it stays 0 after release.
module top;
  logic a, v;
  assign #5 v = v | a;
  initial begin
    a = 1;
    #10 a = 0;
    #10 $display("latched v=%b", v);
    force v = 0;
    #20 release v;
    #20 $display("released v=%b", v);
    $finish;
  end
endmodule
