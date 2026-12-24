`timescale 1ns/1ns
// Each instance of a module has its own copy of the clocking block.
module sub(input logic clk, input integer count);
  clocking cb @(posedge clk);
    input count;
  endclocking
endmodule

module top;
  bit clk1 = 0;
  bit clk2 = 0;
  int count = 0;

  sub u1(clk1, count);
  sub u2(clk2, count);

  initial repeat (25) #1 count++;

  initial begin
    #10 clk1 = 1;
    #10 clk2 = 1;
    #5 $display("u1 %0d, u2 %0d", u1.cb.count, u2.cb.count);
  end
endmodule
