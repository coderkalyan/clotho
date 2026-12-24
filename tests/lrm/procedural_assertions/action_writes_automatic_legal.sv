// 16.14.6.1: an action block may read an automatic variable and modify a static one.
module t;
  bit clk, go;
  bit ok = 1;
  int out;
  always @(go) begin
    automatic int v = 5;
    assert property (@(posedge clk) ok) out = v; else $display("fail");
  end
  initial begin
    #5 go = 1;
    #5 clk = 1;
    #10 $display("%0d", out);
    $finish;
  end
endmodule
