// 16.12, Table 16-3: iff binds tighter than implies.
// One result per tick and assertion: P for a pass, F for a fail.
// a iff (b implies c) gives FFPFPPFP, (a implies b) iff c gives FPFPPFFP.
module precedence_iff_implies;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r, s;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a iff b implies c) r = {r, "P"}; else r = {r, "F"};
  assert property (@(posedge clk) a implies b iff c) s = {s, "P"}; else s = {s, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("a iff b implies c: %s", r);
    $display("a implies b iff c: %s", s);
    $finish;
  end
endmodule
