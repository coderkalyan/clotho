// 16.15 c: a default disable iff in a generate block does not reach the module around it.
module t;
  bit clk, rst, low;
  if (1) begin : g
    default disable iff rst;
  end
  a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
