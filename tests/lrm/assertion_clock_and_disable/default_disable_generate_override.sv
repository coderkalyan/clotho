// 16.15: each generate block's own default disable iff overrides the module's one, always true here.
// r[0] is 1 at the tick at 15, r[1] at the one at 25.
module t;
  bit clk, low;
  bit [1:0] r;
  string fails[2];
  default disable iff 1'b1;
  for (genvar i = 0; i < 2; i++) begin : g
    default disable iff r[i];
    a1: assert property (@(posedge clk) low)
      else fails[i] = {fails[i], $sformatf(" %0d", $time)};
  end
  always #5 clk = !clk;
  initial begin
    #12 r = 2'b01;
    #10 r = 2'b10;
    #10;
    $display("block 0:%s", fails[0]);
    $display("block 1:%s", fails[1]);
    $finish;
  end
endmodule
