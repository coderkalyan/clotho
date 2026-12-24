// 16.5.2: a variable in both the clock and the property has its sampled value in the property.
module top;
  bit clk;

  assert property (@(posedge clk) !clk)
    $display("%0d sampled as 0", $time);
  else
    $display("%0d sampled as 1", $time);

  initial begin
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
