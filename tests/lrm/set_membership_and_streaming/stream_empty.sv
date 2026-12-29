// 11.4.14, Syntax 11-4: a streaming concatenation has at least one operand.
module top;
  byte q [$];
  initial q = {>>{}};
endmodule
