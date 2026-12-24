// 16.14.6.4: disabling the outermost scope of a procedure flushes its queue, although the block has
// already finished, and leaves the queue of another procedure.
module t;
  bit clk, go;
  bit ok = 1;
  always @(go) begin : b
    assert property (@(posedge clk) ok) $display("b"); else $display("fail");
  end
  always @(go) begin : c
    assert property (@(posedge clk) ok) $display("c"); else $display("fail");
  end
  initial begin
    #10 go = 1;
    #0 disable b;
    clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
