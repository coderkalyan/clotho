// 16.15: names in default disable iff are resolved where it stands, not where the assertion does.
module t;
  bit clk, rst, low;
  default disable iff rst;
  if (1) begin : g
    bit rst;
    a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
  end
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
