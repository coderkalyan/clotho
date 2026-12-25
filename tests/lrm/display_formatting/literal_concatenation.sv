// A concatenation of string literals is an expression, not a literal: it is no
// format string, and prints as the number its characters form.
module top;
  initial $display({"%0", "d"}, 4'd5);
endmodule
