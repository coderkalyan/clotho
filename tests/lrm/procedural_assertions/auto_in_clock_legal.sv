// 16.14.6: a clocking event may use a static variable as an index.
module t;
  bit [1:0] clk;
  bit go;
  bit ok = 1;
  int k = 1;
  always @(go)
    for (int i = 0; i < 2; i++)
      assert property (@(posedge clk[k]) ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #5 go = 1;
    #5 clk[1] = 1;
    #10 $finish;
  end
endmodule
