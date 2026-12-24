// 16.12.3 with 16.12.7: not inverts the result of the whole implication, not of
// the consequent at each match. The attempts from ticks 0, 3, 6 and 9 have two
// matches each, where b is 01, 11, 10 and 00. The implication is true only for
// the one from tick 3, and for the eight attempts that have a at 0.
module not_implication_matches;
  bit clk;
  int n;  // the current tick
  logic [0:11] A = 12'b100_100_100_100;
  logic [0:11] B = 12'b001_011_010_000;
  wire a = A[n], b = B[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not (a ##[1:2] 1'b1 |-> b)) pass++; else fail++;

  initial begin
    repeat (24) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
