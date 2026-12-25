// 16.14.6: a clocking event earlier in the time step still starts the attempt in that step.
module t;
  bit clk, go;
  bit ok = 1;
  always @(go)
    assert property (@(posedge clk) ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 clk = 1;
    #0 go = 1;
    #5 clk = 0;
    #5 clk = 1;
    #10 $finish;
  end
endmodule
