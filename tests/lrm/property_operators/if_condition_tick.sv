// 16.12.6: the condition is evaluated at the tick where the if-else starts, not
// again where the selected branch is decided.
// Column k of A, B and C holds the values that the attempt from tick k reads. In
// attempts 1 and 3 the condition is true at the start and false one tick later.
module if_condition_tick;
  bit clk;
  int n;  // the current tick
  logic [0:4] A = 5'b11010;
  logic [0:4] B = 5'b11110;
  logic [0:4] C = 5'b00001;
  wire a = A[n], b = B[n-1], c = C[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) if (a) ##1 b else c) pass++; else fail++;

  initial begin
    repeat (10) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
