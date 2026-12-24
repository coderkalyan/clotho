// 16.14: a concurrent assertion may not stand in a final procedure.
module t;
  bit clk;
  bit ok = 1;
  final
    assert property (@(posedge clk) ok) $display("pass"); else $display("fail");
  initial begin
    #10 clk = 1;
    #10 $finish;
  end
endmodule
