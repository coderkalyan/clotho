// 16.12.9: with an antecedent that admits an empty and a nonempty match, the
// consequent of #=# may hold at the current tick, or at the next one if a holds.
// The attempts from ticks 0 and 4 pass by the nonempty match, those from ticks 1
// and 5 by the empty one.
module followed_by_nonoverlapped_empty_or_match;
  bit clk;
  int n;  // the current tick
  logic [0:6] A = 7'b1010100;
  logic [0:6] B = 7'b0100010;
  wire a = A[n], b = B[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a[*0:1] #=# b) pass++; else fail++;

  initial begin
    repeat (14) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
