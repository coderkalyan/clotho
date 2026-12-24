// A.10 item 52: a stream shall not be nested in a stream target, which is itself a variable_lvalue.
module top;
  byte a, b;
  initial {>>{ {<<4{a}}, b }} = 16'h1234;
endmodule
