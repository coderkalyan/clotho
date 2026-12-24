// 16.14.6.4: disabling a task flushes nothing from the queue of the process that called it.
module t;
  bit clk, go;
  bit ok = 1;
  task leave;
    disable leave;
  endtask
  always @(go) begin
    assert property (@(posedge clk) ok) $display("attempt"); else $display("fail");
    leave();
  end
  initial begin
    #5 go = 1;
    #5 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
