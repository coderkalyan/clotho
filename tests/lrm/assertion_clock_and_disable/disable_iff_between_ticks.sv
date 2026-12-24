// 16.12: a condition true only between ticks disables the attempt under way and no later one.
// rst is 1 from 8 to 9, during the attempt from 5 to 15.
module t;
  bit clk, rst, low;
  bit hi = 1;
  a1: assert property (@(posedge clk) disable iff (rst) hi |=> low)
    else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #8 rst = 1;
    #1 rst = 0;
    #28 $finish;
  end
endmodule
