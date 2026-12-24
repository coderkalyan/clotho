// 16.17, 4.4.2.5: the pass statement of an expect and the statement after it run after the
// Observed region, so after NBA updates.
module top;
  bit clk, a;
  int q;

  always @(posedge clk) q <= q + 1;

  initial begin
    expect (@(posedge clk) a)
      $display("%0d pass q=%0d", $time, q);
    else
      $display("%0d fail", $time);
    $display("%0d after q=%0d", $time, q);
  end

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
