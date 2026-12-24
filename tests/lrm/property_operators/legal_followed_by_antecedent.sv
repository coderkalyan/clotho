// 16.12.9: a negated Boolean in parentheses is a legal antecedent, unlike the
// negated property in followed_by_property_antecedent.
// One result per tick: P for a pass, F for a fail.
module legal_followed_by_antecedent;
  bit clk;
  int n;  // the current tick
  logic [0:3] A = 4'b0011;
  logic [0:3] B = 4'b0101;
  wire a = A[n], b = B[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) (!a) #-# b) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
