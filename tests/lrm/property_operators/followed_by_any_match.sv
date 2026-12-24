// 16.12.9: the consequent has to hold for one match of the antecedent, not for
// the first or for all, also when its evaluations for two matches overlap. One
// attempt has one result.
// The attempt from tick k has matches at k+1 and k+2, which read b at k+3 and k+4.
// For those from ticks 0, 3, 6 and 9 these are 10, 01, 11 and 00; the first three
// pass. The other ten have a at 0 and fail.
module followed_by_any_match;
  bit clk;
  int n;  // the current tick
  logic [0:13] A = 14'b100_100_100_100_00;
  logic [0:13] B = 14'b000_100_010_110_00;
  wire a = A[n], b = B[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a ##[1:2] 1'b1 #-# ##2 b) pass++; else fail++;

  initial begin
    repeat (28) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
