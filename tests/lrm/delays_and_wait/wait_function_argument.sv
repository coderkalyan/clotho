// 9.4.3, 15.5.3: the argument of a function in the condition is an operand, so its
// changes cause the condition to be evaluated again.
`timescale 1ns/1ns
module top;
  int n = 0;
  function automatic bit is_two(int x);
    return x == 2;
  endfunction
  initial repeat (3) #1 n = n + 1;
  initial wait (is_two(n)) $display("%0d", $time);
endmodule
