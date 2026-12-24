// 16.12.5 with 16.12.7: both operands must be true, whichever is decided first,
// and one attempt has one result. The operands are properties, not sequences.
// Column k of A, B and C holds the values that the attempt from tick k reads. With
// a at 1, b alone holds once, c alone twice, both four times and neither once. In
// the last two attempts both operands are true for want of a match.
module and_implications;
  bit clk;
  int n;  // the current tick
  logic [0:9] A = 10'b1_11_1111_1_00;
  logic [0:9] B = 10'b1_00_1111_0_00;
  logic [0:9] C = 10'b0_11_1111_0_00;
  wire a = A[n], b = B[n-1], c = C[n-2];
  int pass[2], fail[2];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) (a |=> b) and (a |-> ##2 c)) pass[0]++; else fail[0]++;
  assert property (@(posedge clk) (a |-> ##2 c) and (a |=> b)) pass[1]++; else fail[1]++;

  initial begin
    repeat (20) #5 clk = ~clk;
    $display("right operand later: pass %0d fail %0d", pass[0], fail[0]);
    $display("left operand later: pass %0d fail %0d", pass[1], fail[1]);
    $finish;
  end
endmodule
