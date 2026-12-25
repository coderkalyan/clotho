// 10.8, 10.9: an operand of a comparison is not in an assignment-like context, so a pattern there
// needs a type.
module top;
  int a [2] = '{1, 2};
  initial begin
    if (a == '{1, 2}) $display("equal");
  end
endmodule
