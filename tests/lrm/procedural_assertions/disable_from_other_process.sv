// 16.14.6.4: disabling an assertion clears all its pending instances and no others, also when they
// are in the queue of another process.
module t;
  bit clk, go;
  bit ok = 1;
  always @(go) begin : b
    repeat (2)
      a1: assert property (@(posedge clk) ok) $display("a1"); else $display("fail");
    a2: assert property (@(posedge clk) ok) $display("a2"); else $display("fail");
  end
  initial begin
    #10 go = 1;
    #0 disable b.a1;
    clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
