// 9.4.1: a delay that evaluates to an unknown or high-impedance value is a zero
// delay. One x or z bit is enough: the other bits do not count as a number. The same
// holds for the delay control of a nonblocking event trigger (15.5.1).
`timescale 1ns/1ns
module top;
  logic [3:0] with_x = 4'b1x01, with_z = 4'b1z01;
  event by_constant, by_variable;
  always @(by_constant) $display("trigger constant %0d", $time);
  always @(by_variable) $display("trigger variable %0d", $time);
  initial begin
    #10;
    #(4'b1x01) $display("x constant %0d", $time);
    #with_x $display("x variable %0d", $time);
    #with_z $display("z variable %0d", $time);
    #10 ->> #(4'b1x01) by_constant;
    #20 ->> #with_x by_variable;
  end
endmodule
