// 16.14: a concurrent assertion may not stand in a task.
module t;
  bit clk;
  bit ok = 1;
  task check;
    assert property (@(posedge clk) ok) $display("pass"); else $display("fail");
  endtask
  initial begin
    check();
    #10 clk = 1;
    #10 $finish;
  end
endmodule
