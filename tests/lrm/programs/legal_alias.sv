// 24.3 (Syntax 24-1): a net alias, which is not a program item, is legal in a
// module.
module top;
  wire a, b;
  assign a = 1'b1;
  alias a = b;
  initial #1 $display("b=%b", b);
endmodule
