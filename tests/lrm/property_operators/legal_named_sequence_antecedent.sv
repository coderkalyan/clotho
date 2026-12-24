// 16.12.7: an instance of a named sequence is a legal antecedent, unlike that of
// a named property in implication_named_property_antecedent.
// One result per tick: P for a pass, F for a fail.
module legal_named_sequence_antecedent;
  bit clk;
  int n;  // the current tick
  logic [0:3] A = 4'b0011;
  logic [0:3] B = 4'b0101;
  wire a = A[n], b = B[n];
  string r;

  sequence s; a; endsequence

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) s |-> b) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule
