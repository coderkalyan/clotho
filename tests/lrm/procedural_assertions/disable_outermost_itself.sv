// 16.14.6.4: a procedure that disables its own outermost scope flushes its queue.
module t;
  bit clk, go;
  bit ok = 1;
  always @(go) begin : b
    assert property (@(posedge clk) ok) $display("attempt"); else $display("fail");
    disable b;
  end
  initial begin
    #5 go = 1;
    #5 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
