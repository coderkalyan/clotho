// 16.14.6: the assertion is not evaluated when reached, so the procedure runs on first.
module t;
  bit clk;
  bit ok = 1;
  always @(posedge clk) begin
    assert property (ok) $display("action"); else $display("fail");
    $display("next statement");
  end
  initial begin
    #10 clk = 1;
    #10 $finish;
  end
endmodule
