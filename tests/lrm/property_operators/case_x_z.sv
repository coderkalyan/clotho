// 16.12.16 with 12.5: an item matches only if every bit is the same, with x and z
// as values of their own and not as wildcards.
// One result per tick: P for a pass, F for a fail. Only the selected property
// holds at ticks 0 to 2; it does not hold at ticks 3 to 5.
module case_x_z;
  bit clk;
  int n;  // the current tick
  logic [0:5] U = 6'bxz01xz;
  logic [0:5] A = 6'b100001;
  logic [0:5] B = 6'b010010;
  logic [0:5] C = 6'b001011;
  wire u = U[n], a = A[n], b = B[n], c = C[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (u) 1'bx: a; 1'bz: b; default: c; endcase) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (12) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
