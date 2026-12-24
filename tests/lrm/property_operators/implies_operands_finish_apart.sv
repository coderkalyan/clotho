// 16.12.8: the result of implies follows from the results of both operands,
// whichever is decided first, and one attempt has one result.
// Column k of A, B and C holds the values that the attempt from tick k reads. The
// sequence holds in attempts 2 and 4, c in attempts 3 and 4.
module implies_operands_finish_apart;
  bit clk;
  int n;  // the current tick
  logic [0:6] A = 7'b1111100;
  logic [0:6] B = 7'b0010100;
  logic [0:6] C = 7'b0001100;
  wire a = A[n], b = B[n-2], c = C[n];
  int pass[2], fail[2];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) (a ##2 b) implies c) pass[0]++; else fail[0]++;
  assert property (@(posedge clk) c implies (a ##2 b)) pass[1]++; else fail[1]++;

  initial begin
    repeat (14) #5 clk = ~clk;
    $display("left operand later: pass %0d fail %0d", pass[0], fail[0]);
    $display("right operand later: pass %0d fail %0d", pass[1], fail[1]);
    $finish;
  end
endmodule
