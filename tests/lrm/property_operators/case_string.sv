// 16.12.16 with 12.5: the comparison covers all characters of a string. The items
// differ only in the first of ten characters.
// One result per tick: P for a pass, F for a fail. The first item matches at ticks 0
// and 1, the second at ticks 2 and 3.
module case_string;
  bit clk;
  int n;  // the current tick
  logic [0:3] S = 4'b1100;
  logic [0:3] A = 4'b1001;
  logic [0:3] B = 4'b0110;
  wire s = S[n], a = A[n], b = B[n];
  string q;
  string r;

  always_comb
    if (s) q = "Abcdefghij";
    else q = "Bbcdefghij";

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) case (q) "Abcdefghij": a; "Bbcdefghij": b; default: 0; endcase) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
