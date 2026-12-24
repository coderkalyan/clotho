// 16.14.6.1, 16.12: a const cast in the disable condition has the value saved at queueing, whatever
// the variable holds during the attempt.
module t;
  bit clk, go, r, s;
  bit ok = 1;
  always @(go) begin
    s = 1;
    assert property (@(posedge clk) disable iff (const'(s)) ok) $display("saved 1: not disabled");
    else $display("fail");
    s = 0;
    r = 0;
    assert property (@(posedge clk) disable iff (const'(r)) ok) $display("saved 0: evaluated");
    else $display("fail");
    r = 1;
  end
  initial begin
    #5 go = 1;
    #5 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
