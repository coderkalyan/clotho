// 16.12, Table 16-3: not binds tighter than or.
// One result per tick: P for a pass, F for a fail. not (a or b) gives PFFF.
module precedence_not_or;
  bit clk;
  int n;  // the current tick
  logic [0:3] A = 4'b0011;
  logic [0:3] B = 4'b0101;
  wire a = A[n], b = B[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not a or b) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
