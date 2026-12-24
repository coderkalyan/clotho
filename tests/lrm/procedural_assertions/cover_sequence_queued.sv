// 16.14.6: each queued cover sequence instance reports all of its own matches.
module t;
  bit clk;
  bit ok = 1;
  bit start = 1;
  always @(posedge clk)
    if (start)
      repeat (2)
        cover sequence (ok ##[1:2] ok) $display("match at %0d", $time);
  initial begin
    #10 clk = 1;
    #5 clk = 0; start = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #10 $finish;
  end
endmodule
