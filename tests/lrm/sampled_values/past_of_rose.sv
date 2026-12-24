// $past of a value change function is its value at the past tick.
module top;
  bit clk, v;

  cover property (@(posedge clk) $past($rose(v)))
    $display("%0d: v rose at the previous tick", $time);

  initial begin
    #10 clk = 1;
    #5 clk = 0;
    v = 1;
    #5 clk = 1;   // v rose at 20
    #5 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5;
  end
endmodule
