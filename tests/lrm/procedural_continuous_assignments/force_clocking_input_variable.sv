// 14.16.2: only a variable associated with an output clockvar is barred from being
// forced. One associated with an input clockvar is not.
module top;
  logic clk = 1'b0;
  logic i = 1'b0;
  logic o;
  clocking cb @(posedge clk);
    input i;
    output o;
  endclocking
  initial begin
    #1 force i = 1'b1;
    #1 $display("forced: %b", i);
  end
endmodule
