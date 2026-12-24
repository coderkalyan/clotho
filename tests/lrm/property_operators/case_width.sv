// 16.12.16 with 12.5: the expressions are compared at the length of the longest,
// so a longer item is not cut to the length of the case expression.
// One result per tick: P for a pass, F for a fail. The second item matches.
module case_width;
  bit clk;
  int n;  // the current tick
  logic [1:0] s = 2'b11;
  logic [0:1] A = 2'b01;
  logic [0:1] B = 2'b10;
  logic [0:1] C = 2'b01;
  wire a = A[n], b = B[n], c = C[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (s) 3'b111: a; 3'b011: b; default: c; endcase) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (4) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
