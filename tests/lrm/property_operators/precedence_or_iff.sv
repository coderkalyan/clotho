// 16.12, Table 16-3: or binds tighter than iff.
// One result per tick and assertion: P for a pass, F for a fail.
// a or (b iff c) gives PFFPPPPP, (a iff b) or c gives PPFPFPPP.
module precedence_or_iff;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r, s;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a or b iff c) r = {r, "P"}; else r = {r, "F"};
  assert property (@(posedge clk) a iff b or c) s = {s, "P"}; else s = {s, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("a or b iff c: %s", r);
    $display("a iff b or c: %s", s);
    $finish;
  end
endmodule
