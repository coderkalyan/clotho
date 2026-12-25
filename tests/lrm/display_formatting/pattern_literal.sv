// %p prints a string literal in quotes, although its type is a vector. The
// letter may be uppercase.
module top;
  initial $display("%P;", "abc");
endmodule
