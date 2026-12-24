`timescale 1ns/1ns
// A skew may be a parameter or a constant expression, with a value for each instance.
module sub #(parameter int S = 1) (input logic clk, input integer count);
  clocking cb @(posedge clk);
    input #S a = count;
    input #(S + 1) b = count;
  endclocking
endmodule

module top;
  bit clk = 0;
  int count = 0;

  sub u1(clk, count);
  sub #(4) u2(clk, count);

  initial repeat (10) #1 count++;

  initial begin
    #10 clk = 1;
    #1;
    $display("u1 %0d %0d", u1.cb.a, u1.cb.b);
    $display("u2 %0d %0d", u2.cb.a, u2.cb.b);
  end
endmodule
