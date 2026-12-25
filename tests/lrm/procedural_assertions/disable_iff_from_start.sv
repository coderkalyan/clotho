// 16.14.6, 16.12: the attempt begins at the clocking event, so a disable condition that held
// only while the instance waited for it has no effect.
module t;
  bit clk, go;
  bit ok = 1;
  bit rst = 1;
  always @(go)
    assert property (@(posedge clk) disable iff (rst) ok) $display("attempt at %0d", $time);
    else $display("fail");
  initial begin
    #5 go = 1;
    #2 rst = 0;
    #3 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
