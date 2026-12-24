// 16.12, Table 16-3: and binds tighter than or. The negation makes the or one of
// properties, not of sequences.
// One result per tick: P for a pass, F for a fail. (not a or b) and c gives
// FPFPFFFP.
module precedence_or_and;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not a or b and c) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
