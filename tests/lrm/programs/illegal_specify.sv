// 24.3 (Syntax 24-1): a specify block is not a program item.
module top;
endmodule

program p;
  specify specparam tp = 1; endspecify
  initial #1;
endprogram
