// 16.14.6.2: resuming from a delay or from a join, here in the same time step, is no flush point.
module t;
  bit clk;
  bit ok = 1;
  initial begin
    #10;
    assert property (@(posedge clk) ok) $display("attempt"); else $display("fail");
    #0;
    fork
      #0;
    join
  end
  initial begin
    #10 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
