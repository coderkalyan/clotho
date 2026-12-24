// 11.4.3: the unary operators take precedence over the binary ones, ** too.
module test;
  int three = 3, two = 2;
  initial $display("-3 ** 2 = %0d", -three ** two);
endmodule
