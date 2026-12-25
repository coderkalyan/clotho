// 16.14.1, 4.4.2.6: pass and fail statements run in the Reactive region, after NBA updates.
module top;
  bit clk, a;
  int q;

  always @(posedge clk) q <= q + 1;

  assert property (@(posedge clk) a)
    $display("%0d pass q=%0d", $time, q);
  else
    $display("%0d fail q=%0d", $time, q);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0; a = 0;
    #5 clk = 1;
  end
endmodule
