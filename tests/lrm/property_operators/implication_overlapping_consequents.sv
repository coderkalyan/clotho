// 16.12.7: the consequent must hold for every match of the antecedent. It is
// evaluated separately for each match, also while its evaluation for an earlier
// match is still running, and one attempt has one result.
// The attempt from tick k has matches at k+1 and k+2, which need b at k+3 and k+4.
// For those from ticks 0, 3, 6 and 9 these are 10, 01, 11 and 00; only the one from
// tick 6 passes. The other ten have a at 0 and pass.
module implication_overlapping_consequents;
  bit clk;
  int n;  // the current tick
  logic [0:13] A = 14'b100_100_100_100_00;
  logic [0:13] B = 14'b000_100_010_110_00;
  wire a = A[n], b = B[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a ##[1:2] 1'b1 |-> ##2 b) pass++; else fail++;

  initial begin
    repeat (28) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
