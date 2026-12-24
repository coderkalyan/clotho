`timescale 1ns/1ns
// An edge that iff filters out neither triggers the block nor samples its inputs. The
// condition has its value from the edge, not from after the NBA region.
module top;
  bit clk = 0;
  bit en = 0;
  int count = 0;

  clocking cb @(posedge clk iff en);
    input count;
  endclocking

  initial repeat (50) #1 count++;

  initial begin
    #10 clk = 1;
    #10 clk = 0; en = 1;
    #10 clk = 1; en <= 0;
    #10 clk = 0;
    #10 clk = 1; en <= 1;
    #5  $display("held %0d", cb.count);
  end

  always @(cb) $display("at %0d: %0d", $time, cb.count);
endmodule
