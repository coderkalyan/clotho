// 20.6.2: $bits does not evaluate its operand, so a property can be measured
// through a null handle.
class C;
  shortint x;
endclass

module top;
  C c;
  initial $display("property %0d", $bits(c.x));
endmodule
