// 16.18: cb.a is sampled only by cb, so on another clock it keeps the value of cb's last event.
// a is 1 at 5, 0 at 10 and 15, 1 from 17 on.
module t;
  bit clk;
  bit a = 1;
  clocking cb @(posedge clk); input a; endclocking
  a1: assert property (@(negedge clk) cb.a) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #7 a = 0;
    #10 a = 1;
    #15 $finish;
  end
endmodule
