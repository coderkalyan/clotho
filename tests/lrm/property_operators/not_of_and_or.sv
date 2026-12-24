// 16.12.3 with 16.12.4 and 16.12.5: not inverts the result of a conjunction and of a
// disjunction. Moved inside, it would have to turn one into the other.
// Column k of A, B and C holds the values that the attempt from tick k reads. With
// a at 1, b alone holds once, c alone twice, both four times and neither once. In
// the last two attempts a is 0.
module not_of_and_or;
  bit clk;
  int n;  // the current tick
  logic [0:9] A = 10'b1_11_1111_1_00;
  logic [0:9] B = 10'b1_00_1111_0_00;
  logic [0:9] C = 10'b0_11_1111_0_00;
  wire a = A[n], b = B[n-1], c = C[n-2];
  int pass[2], fail[2];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not ((a |=> b) and (a |-> ##2 c))) pass[0]++; else fail[0]++;
  assert property (@(posedge clk) not ((a |=> b) or (a |-> ##2 c))) pass[1]++; else fail[1]++;

  initial begin
    repeat (20) #5 clk = ~clk;
    $display("not and: pass %0d fail %0d", pass[0], fail[0]);
    $display("not or: pass %0d fail %0d", pass[1], fail[1]);
    $finish;
  end
endmodule
