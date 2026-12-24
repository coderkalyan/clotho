module top;
  logic clk = 1'b0;
  logic i = 1'b0;
  logic o;
  clocking cb @(posedge clk);
    input i;
    output o;
  endclocking
  initial begin
    #1 force cb.o = 1'b1;
  end
endmodule
