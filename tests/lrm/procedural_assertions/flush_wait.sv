// 16.14.6.2: resuming from a wait statement that suspended the process flushes its queue.
module t;
  bit clk, go;
  bit ok = 1;
  initial begin
    #10;
    assert property (@(posedge clk) ok) $display("before wait"); else $display("fail");
    wait (go);
    assert property (@(posedge clk) ok) $display("after wait"); else $display("fail");
  end
  initial begin
    #10;
    #0 go = 1;
    #0 clk = 1;
    #10 $finish;
  end
endmodule
