// 16.14.6.1: a static variable is sampled in the time step of the clocking event, not in the one
// that queued the instance.
module t;
  bit clk, go;
  int x = 1;
  always @(go)
    assert property (@(posedge clk) x == 2) $display("value at the clock");
    else $display("other value");
  initial begin
    #5 go = 1;
    #2 x = 2;
    #3 clk = 1;
    #10 $finish;
  end
endmodule
