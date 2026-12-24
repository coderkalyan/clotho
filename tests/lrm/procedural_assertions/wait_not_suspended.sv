// 16.14.6.2: a wait whose condition already holds does not suspend and is no flush point.
module t;
  bit clk;
  bit ok = 1;
  initial begin
    #10;
    assert property (@(posedge clk) ok) $display("attempt"); else $display("fail");
    wait (ok);
  end
  initial begin
    #10 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
