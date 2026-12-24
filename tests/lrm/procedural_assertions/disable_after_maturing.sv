// 16.14.6.4: no disable affects an instance that has matured and waits for its clocking event.
module t;
  bit clk, go;
  bit ok = 1;
  always @(go) begin : b
    a1: assert property (@(posedge clk) ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #5 go = 1;
    #2 disable b.a1;
    disable b;
    #3 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
