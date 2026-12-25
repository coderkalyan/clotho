// 9.4, 9.4.1: the delay expression is a function of the current state, evaluated
// each time the statement is reached: delays of 1, 2 and 3.
`timescale 1ns/1ns
module top;
  int regr = 1;
  initial
    repeat (3) begin
      #regr regr = regr + 1;
      $display("regr=%0d at %0d", regr, $time);
    end
endmodule
