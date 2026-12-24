// 10.3.4, 28.11: a continuous assignment drives with its own strength, not its operand's.
module top;
  wire (weak1, weak0) a = 1'b1;
  wire b = a;
  initial #1 $display("%v %v", a, b);
endmodule
