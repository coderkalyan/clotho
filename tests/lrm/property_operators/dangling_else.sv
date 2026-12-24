// 16.12.6 with 12.4: an else belongs to the nearest if that lacks one.
// One result per tick and assertion: P for a pass, F for a fail. a is false at ticks
// 0 and 1; b is false at ticks 2 and 3. With the else on the outer if, the first
// line would be FPPPFP.
module dangling_else;
  bit clk;
  int n;  // the current tick
  logic [0:5] A = 6'b001111;
  logic [0:5] B = 6'b000011;
  logic [0:5] C = 6'b000001;
  logic [0:5] D = 6'b010110;
  logic [0:5] E = 6'b100000;
  wire a = A[n], b = B[n], c = C[n], d = D[n], e = E[n];
  string r[2];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) if (a) if (b) c else d) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) if (a) if (b) c else d else e) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};

  initial begin
    repeat (12) #5 clk = ~clk;
    $display("one else: %s", r[0]);
    $display("two: %s", r[1]);
    $finish;
  end
endmodule
