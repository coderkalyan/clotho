// 16.14.6.4: a disable clears pending instances only; one queued after it matures.
module t;
  bit clk, go;
  bit ok = 1;
  always @(go)
    for (int i = 0; i < 2; i++) begin
      a1: assert property (@(posedge clk) ok) $display("attempt"); else $display("fail");
      if (i == 0) disable a1;
    end
  initial begin
    #5 go = 1;
    #5 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
