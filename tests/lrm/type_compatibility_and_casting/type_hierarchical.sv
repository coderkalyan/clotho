// The operand of the type operator cannot contain a hierarchical reference.
module sub;
  int x;
endmodule
module top;
  sub u();
  var type(u.x) y;
  initial $display("done");
endmodule
