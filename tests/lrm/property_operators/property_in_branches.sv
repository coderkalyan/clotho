// 16.12.6 and 16.12.16: a branch of an if-else and an item of a case hold any
// property, not only a sequence.
// Column k of S, A, B and C holds the values that the attempt from tick k reads.
// Attempts 0 to 2 select a |=> b, which is false only in attempt 1. The others
// select the other property, which reads c.
module property_in_branches;
  bit clk;
  int n;  // the current tick
  logic [0:5] S = 6'b111000;
  logic [0:5] A = 6'b110000;
  logic [0:5] B = 6'b100000;
  logic [0:5] C = 6'b000001;
  wire s = S[n], a = A[n], b = B[n-1], c = C[n];
  int pass[2], fail[2];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (s) 1'b1: a |=> b; default: not c; endcase) pass[0]++; else fail[0]++;
  assert property (@(posedge clk) if (!s) c else (a |=> b)) pass[1]++; else fail[1]++;

  initial begin
    repeat (12) #5 clk = ~clk;
    $display("case: pass %0d fail %0d", pass[0], fail[0]);
    $display("else: pass %0d fail %0d", pass[1], fail[1]);
    $finish;
  end
endmodule
