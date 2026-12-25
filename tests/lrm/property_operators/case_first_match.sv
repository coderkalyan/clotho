// 16.12.16: the items are searched in order and the search ends at the first that
// matches. The items need not be constant (12.5).
// One result per tick: P for a pass, F for a fail. Both items match at ticks 0
// and 1, the second alone at ticks 2 and 3, the first alone at tick 4.
module case_first_match;
  bit clk;
  int n;  // the current tick
  logic [0:4] A = 5'b11001;
  logic [0:4] B = 5'b11110;
  logic [0:4] C = 5'b10100;
  logic [0:4] D = 5'b01011;
  wire a = A[n], b = B[n], c = C[n], d = D[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (1'b1) a: c; b: d; endcase) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (10) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
