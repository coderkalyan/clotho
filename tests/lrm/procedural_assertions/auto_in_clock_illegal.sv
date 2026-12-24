// 16.14.6: a clocking event may not use an automatic variable, not even as an index.
module t;
  bit [1:0] clk;
  bit go;
  bit ok = 1;
  always @(go)
    for (int i = 0; i < 2; i++)
      assert property (@(posedge clk[i]) ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #5 go = 1;
    #5 clk[1] = 1;
    #10 $finish;
  end
endmodule
