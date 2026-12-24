// 16.12.3 with 16.12.9: not inverts the result of a followed-by. Moved inside, it would
// have to turn the followed-by into an implication.
// Column k of A, B and C holds the values that the attempt from tick k reads. With
// a at 1, b alone holds once, c alone twice, both four times and neither once. In
// the last two attempts a is 0.
module not_of_operators;
  bit clk;
  int n;  // the current tick
  logic [0:9] A = 10'b1_11_1111_1_00;
  logic [0:9] B = 10'b1_00_1111_0_00;
  logic [0:9] C = 10'b0_11_1111_0_00;
  wire a = A[n], b = B[n-1], c = C[n-2];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not (a ##1 b #=# c)) pass++; else fail++;

  initial begin
    repeat (20) #5 clk = ~clk;
    $display("not followed-by: pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
