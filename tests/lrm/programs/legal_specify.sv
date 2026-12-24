// 24.3 (Syntax 24-1): a specify block, which is not a program item, is legal in
// a module.
module top;
  specify specparam tp = 1; endspecify
  initial $display("module ran");
endmodule
