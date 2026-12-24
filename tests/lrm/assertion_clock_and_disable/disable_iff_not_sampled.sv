// 16.12: from the start to the end of an attempt, both in Observed, the condition is read live.
// Ticks are at 5, 15, ... 55. rst rises by NBA at the tick at 25 and falls by NBA at that at 35:
// the attempt ending at 25 and the one from 25 to 35 are disabled, the one from 35 is not.
// $sampled(rst) is still 0 at 25 and still 1 at 35 (16.9.3).
module t;
  bit clk, rst, low;
  bit hi = 1;
  string fails[5];
  function automatic void note(int k);
    fails[k] = {fails[k], $sformatf(" %0d", $time)};
  endfunction
  property clause_only;
    disable iff (rst) hi |=> low;
  endproperty
  property clock_and_clause;
    @(posedge clk) disable iff (rst) hi |=> low;
  endproperty
  a0: assert property (@(posedge clk) disable iff (rst) hi |=> low) else note(0);
  a1: assert property (@(posedge clk) clause_only) else note(1);
  a2: assert property (clock_and_clause) else note(2);
  if (1) begin : g
    default disable iff rst;
    a3: assert property (@(posedge clk) hi |=> low) else note(3);
  end
  a4: assert property (@(posedge clk) disable iff ($sampled(rst)) hi |=> low) else note(4);
  always #5 clk = !clk;
  initial begin
    repeat (3) @(posedge clk);
    rst <= 1;
    @(posedge clk);
    rst <= 0;
    #22;
    $display("statement:%s", fails[0]);
    $display("clause in property:%s", fails[1]);
    $display("clock and clause in property:%s", fails[2]);
    $display("default:%s", fails[3]);
    $display("$sampled:%s", fails[4]);
    $finish;
  end
endmodule
