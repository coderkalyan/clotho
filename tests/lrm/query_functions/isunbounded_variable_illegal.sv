// 20.6.3: the operand of $isunbounded has to be a parameter name.
module top;
  int v;
  initial $display("%b", $isunbounded(v));
endmodule
