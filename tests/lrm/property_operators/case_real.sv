// 16.12.16 with 12.5 and 11.4.5: a real case expression is compared by value. It is
// not rounded, an integer item is converted to real, -0.0 equals 0.0, and a NaN
// equals nothing, not even itself.
// One result per tick and assertion: P for a pass, F for a fail. a belongs to the
// item and b to the default. x is 1.0 at ticks 0 and 1 and 1.25 at ticks 2 and 3.
module case_real;
  bit clk;
  int n;  // the current tick
  logic [0:3] S = 4'b1100;
  logic [0:3] A = 4'b1001;
  logic [0:3] B = 4'b0110;
  wire s = S[n], a = A[n], b = B[n];
  real x;
  real minus_zero = $bitstoreal(64'h8000_0000_0000_0000);
  real nan = $bitstoreal(64'h7ff8_0000_0000_0000);
  string r[3];

  always_comb
    if (s) x = 1.0;
    else x = 1.25;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (x) 1: a; default: b; endcase) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) case (minus_zero) 0.0: a; default: b; endcase) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};
  assert property (@(posedge clk) case (nan) nan: a; default: b; endcase) r[2] = {r[2], "P"}; else r[2] = {r[2], "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("integer item: %s", r[0]);
    $display("minus zero: %s", r[1]);
    $display("NaN: %s", r[2]);
    $finish;
  end
endmodule
