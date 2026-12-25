// 20.6.2: outside a constant expression the operand of $bits may be a
// hierarchical reference.
module sub;
  logic [6:0] v;
endmodule

module top;
  sub u();
  initial $display("bits %0d", $bits(u.v));
endmodule
