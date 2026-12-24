// 16.14: a concurrent assertion may not stand in a function.
module t;
  bit clk;
  bit ok = 1;
  function void check;
    assert property (@(posedge clk) ok) $display("pass"); else $display("fail");
  endfunction
  initial begin
    check();
    #10 clk = 1;
    #10 $finish;
  end
endmodule
