// 9.4.3: the statement of the wait is evaluated only once the condition is true, so
// its delay of 10 starts at time 5 and b is read at 15.
`timescale 1ns/1ns
module top;
  logic enable = 1;
  int a = 0, b = 1;
  initial begin
    wait (!enable) #10 a = b;
    $display("a=%0d at %0d", a, $time);
  end
  initial begin
    #5 enable = 0;
    #7 b = 2;
  end
endmodule
