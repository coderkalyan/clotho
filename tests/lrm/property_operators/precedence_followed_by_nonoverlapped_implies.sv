// 16.12, Table 16-3: implies binds tighter than #=#, so c is read one tick after a.
// The attempts from ticks 0, 3 and 4 have a match. One tick later b holds for the
// first two, and c only for the first. (a #=# b) implies c, which reads c at once,
// gives pass 5 fail 1.
module precedence_followed_by_nonoverlapped_implies;
  bit clk;
  int n;  // the current tick
  logic [0:5] A = 6'b100110;
  logic [0:5] B = 6'b010010;
  logic [0:5] C = 6'b010100;
  wire a = A[n], b = B[n], c = C[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a #=# b implies c) pass++; else fail++;

  initial begin
    repeat (12) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
