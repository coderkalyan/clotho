// 16.14.6.1, 6.24.1: a const cast in a disable condition is read once for an attempt and kept.
// r rises by NBA at the tick at 15 and falls by NBA at the one at 25. A module-level attempt reads
// it in the Observed region where it starts, a procedural one when it is queued, before the NBA.
module t;
  bit clk, r, low;
  bit hi = 1;
  string fails[2];
  function automatic void note(int k);
    fails[k] = {fails[k], $sformatf(" %0d", $time)};
  endfunction
  a0: assert property (@(posedge clk) disable iff (const'(r)) hi |=> low) else note(0);
  always @(posedge clk)
    a1: assert property (@(posedge clk) disable iff (const'(r)) hi |=> low) else note(1);
  always #5 clk = !clk;
  initial begin
    repeat (2) @(posedge clk);
    r <= 1;
    @(posedge clk);
    r <= 0;
    #12;
    $display("module level:%s", fails[0]);
    $display("procedural:%s", fails[1]);
    $finish;
  end
endmodule
