// 16.12.16: a case without default is true when no item matches.
// One result per tick: P for a pass, F for a fail. s counts from 0 to 3.
module case_no_match;
  bit clk;
  int n;  // the current tick
  wire [1:0] s = n[1:0];
  logic a = 0;
  logic [0:3] B = 4'b0100;
  wire b = B[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (s) 2'd0: a; 2'd1: b; endcase) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
