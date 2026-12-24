// A module may contain specify parameters outside a specify block.
module top;
  specparam tp = 3;
  initial $display("tp=%0d", tp);
endmodule
