// 16.12.16: the default is ignored during the search, so an item that matches is
// used even when the default is written before it.
// One result per tick: P for a pass, F for a fail. s is 1, 1, 2, 2.
module case_default_first;
  bit clk;
  int n;  // the current tick
  wire [1:0] s = n[1] ? 2'd2 : 2'd1;
  logic [0:3] A = 4'b0110;
  logic [0:3] B = 4'b1001;
  wire a = A[n], b = B[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (s) default: a; 2'd1: b; endcase) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
