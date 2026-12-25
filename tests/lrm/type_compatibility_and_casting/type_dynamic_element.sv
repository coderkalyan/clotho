// The operand of the type operator cannot refer to an element of a dynamic array.
module top;
  int d [];
  var type(d[0]) y;
  initial $display("done");
endmodule
