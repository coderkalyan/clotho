// 16.14.6.2: resuming from an event control inside a called task flushes the queue of the process.
module t;
  bit clk, go;
  bit ok = 1;
  task pause;
    @(go);
  endtask
  initial begin
    #10;
    assert property (@(posedge clk) ok) $display("before"); else $display("fail");
    pause();
    assert property (@(posedge clk) ok) $display("after"); else $display("fail");
  end
  initial begin
    #10;
    #0 go = 1;
    #0 clk = 1;
    #10 $finish;
  end
endmodule
