// 20.6.3: the operand of $isunbounded has to be a parameter name, not $ itself.
module top;
  initial $display("%b", $isunbounded($));
endmodule
