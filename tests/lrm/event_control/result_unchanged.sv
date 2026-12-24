// 9.4.2: a change of an operand that leaves the result as it was is not an event.
module top;
  int a = 0, b = 1;

  always @((a == b)) $display("change at %0d", $time);

  initial begin
    #1 a = 2;  // still unequal
    #1 a = 1;  // equal
    #1 b = 3;  // unequal
    #1 b = 4;  // still unequal
  end
endmodule
