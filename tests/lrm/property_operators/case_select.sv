// 16.12.16: a case has the result of the property whose item matches. An item may
// list several expressions; the default is used when no item matches.
// One result per tick: P for a pass, F for a fail. s counts from 0 to 3 twice.
// Only the selected property holds in the first round, only the others in the
// second.
module case_select;
  bit clk;
  int n;  // the current tick
  wire [1:0] s = n[1:0];
  logic [0:7] A = 8'b1000_0111;
  logic [0:7] B = 8'b0110_1001;
  logic [0:7] C = 8'b0001_1110;
  wire a = A[n], b = B[n], c = C[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (s) 2'd0: a; 2'd1, 2'd2: b; default: c; endcase) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
