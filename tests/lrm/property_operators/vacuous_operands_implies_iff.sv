// 16.12.8 with 16.12.7 and 16.12.16: an implication without a match and a case without
// a matching item are true, and implies and iff treat them as true. The left operand
// is false only at ticks 4 and 5, and true for want of a match at ticks 0 to 3.
// One result per tick and assertion: P for a pass, F for a fail.
module vacuous_operands_implies_iff;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r[3];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) (a |-> b) implies c) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) (case (a) 1'b1: b; endcase) implies c) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};
  assert property (@(posedge clk) (a |-> b) iff c) r[2] = {r[2], "P"}; else r[2] = {r[2], "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("implication implies: %s", r[0]);
    $display("case implies: %s", r[1]);
    $display("implication iff: %s", r[2]);
    $finish;
  end
endmodule
