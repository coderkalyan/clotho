// A string literal that supplies the value for %s is plain text: a percent sign
// in it is no format and takes no argument.
module top;
  initial $display("%s|%0d", "100%d", 5);
endmodule
