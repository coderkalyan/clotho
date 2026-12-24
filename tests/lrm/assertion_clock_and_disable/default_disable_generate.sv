// 16.15: the default condition extends to generate blocks, nested ones too.
module t;
  bit clk, rst, low;
  default disable iff rst;
  if (1) begin : g
    if (1) begin : h
      a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
    end
  end
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
