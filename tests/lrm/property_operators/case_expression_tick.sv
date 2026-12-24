// 16.12.16: the item is selected at the tick where the case starts, not again
// where the selected property is decided.
// Column k of S, B and C holds the values that the attempt from tick k reads. In
// attempts 1 and 3 s is 1 at the start and 0 one tick later.
module case_expression_tick;
  bit clk;
  int n;  // the current tick
  logic [0:4] S = 5'b11010;
  logic [0:4] B = 5'b11110;
  logic [0:4] C = 5'b00001;
  wire s = S[n], b = B[n-1], c = C[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (s) 1'b1: ##1 b; default: c; endcase) pass++; else fail++;

  initial begin
    repeat (10) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
