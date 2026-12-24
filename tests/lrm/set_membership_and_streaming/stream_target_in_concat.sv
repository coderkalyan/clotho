// A.10 item 52: a stream target shall not be nested in another variable_lvalue.
module top;
  byte a, b;
  initial {{>>{a}}, b} = 16'h1234;
endmodule
