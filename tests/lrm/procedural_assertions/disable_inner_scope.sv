// 16.14.6.4: disabling a scope that is not the outermost flushes nothing.
module t;
  bit clk, go;
  bit ok = 1;
  always @(go) begin : outer
    begin : inner
      assert property (@(posedge clk) ok) $display("attempt"); else $display("fail");
      disable inner;
    end
  end
  initial begin
    #5 go = 1;
    #5 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
