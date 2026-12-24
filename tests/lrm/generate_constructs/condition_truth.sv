// 27.5, 12.4: a generate condition is true when its value is known and nonzero.
module top;
  if (1'bx)
    initial #1 $display("x: then");
  else
    initial #1 $display("x: else");

  if (2'b1x)
    initial #2 $display("1x: then");
  else
    initial #2 $display("1x: else");

  if (64'h1_0000_0000)
    initial #3 $display("bit 32: then");
  else
    initial #3 $display("bit 32: else");

  for (genvar i = 0; (i < 2) ? 1'b1 : 1'bx; i++) begin : g
    initial #(4 + i) $display("loop until x: %0d", i);
  end
endmodule
