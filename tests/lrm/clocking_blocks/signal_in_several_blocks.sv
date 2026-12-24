`timescale 1ns/1ns
// Three blocks sample the same signal on one clock signal, each with its own edge and skew.
module top;
  bit clk = 0;
  int count = 0;

  clocking cb1 @(posedge clk);
    input count;
  endclocking

  clocking cb2 @(negedge clk);
    input count;
  endclocking

  clocking cb3 @(posedge clk);
    input #5 count;
  endclocking

  initial repeat (25) #1 count++;

  initial begin
    #10 clk = 1;
    #10 clk = 0;
    #5;
    $display("posedge %0d", cb1.count);
    $display("negedge %0d", cb2.count);
    $display("posedge, skew 5: %0d", cb3.count);
  end
endmodule
