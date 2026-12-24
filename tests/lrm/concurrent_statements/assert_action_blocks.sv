// 16.5, 16.14.1: evaluated only at clock ticks; pass statement if true, fail statement if false.
module top;
  bit clk, a;

  assert property (@(posedge clk) a)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    a = 1;
    #5 clk = 1;
    #1 a = 0;  // low only between ticks
    #1 a = 1;
    #3 clk = 0;
    #5 clk = 1;
    #1 a = 0;
    #4 clk = 0;
    #5 clk = 1;
    #1 a = 1;  // high only between ticks
    #1 a = 0;
    #3 clk = 0;
  end
endmodule
