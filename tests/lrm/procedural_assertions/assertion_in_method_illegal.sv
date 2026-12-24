// 16.14: a concurrent assertion may not stand in a class method.
module t;
  bit clk;
  bit ok = 1;
  class C;
    function void check();
      assert property (@(posedge clk) ok) $display("pass"); else $display("fail");
    endfunction
  endclass
  C c = new;
  initial begin
    c.check();
    #10 clk = 1;
    #10 $finish;
  end
endmodule
