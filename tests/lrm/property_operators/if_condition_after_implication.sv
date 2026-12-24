// 16.12.6 with 16.12.7: the condition of an if-else in a consequent is evaluated
// where the consequent starts, not where the attempt starts. The if-else needs no
// parentheses there, as in rule5 of 16.12.20.
// Column k of A, B, C and D holds the values that the attempt from tick k reads.
// Attempts 0 to 4 select a true branch, attempt 5 a false one.
module if_condition_after_implication;
  bit clk;
  int n;  // the current tick
  logic [0:6] A = 7'b1111110;
  logic [0:6] C = 7'b1100110;
  logic [0:6] B = 7'b1100100;
  logic [0:6] D = 7'b0011010;
  wire a = A[n], c = C[n-1], b = B[n-1], d = D[n-1];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a |=> if (c) b else d) pass++; else fail++;

  initial begin
    repeat (14) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
