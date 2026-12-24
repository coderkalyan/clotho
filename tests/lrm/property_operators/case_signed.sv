// 16.12.16 with 12.5: the comparison is signed only if the case expression and all
// item expressions are signed. One unsigned item makes every comparison unsigned.
// One result per tick and assertion: P for a pass, F for a fail. m is -1, -1, 1, 1.
module case_signed;
  bit clk;
  int n;  // the current tick
  wire signed [1:0] m = n[1] ? 2'b01 : 2'b11;
  logic signed [3:0] w = -1;
  logic [3:0] u = 0;
  logic [0:3] A = 4'b1001;
  logic [0:3] B = 4'b0110;
  wire a = A[n], b = B[n];
  string r, s;

  always @(negedge clk) n <= n + 1;

  // -1 is sign-extended to 4'b1111 and matches w
  assert property (@(posedge clk) case (m) w: a; default: b; endcase) r = {r, "P"}; else r = {r, "F"};
  // u is unsigned: -1 is zero-extended to 4'b0011 and matches neither item
  assert property (@(posedge clk) case (m) w: a; u: a; default: b; endcase) s = {s, "P"}; else s = {s, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("signed %s", r);
    $display("unsigned %s", s);
    $finish;
  end
endmodule
