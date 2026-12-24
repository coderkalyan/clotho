// An undeclared target becomes a scalar net, whatever the width of the right-hand side.
module top;
  assign n = 1'b1;
  assign {c, s} = 2'b10;
  initial #1 $display("n=%b c=%b s=%b", n, c, s);
endmodule
