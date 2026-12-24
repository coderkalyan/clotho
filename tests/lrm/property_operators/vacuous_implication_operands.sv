// 16.12.3 to 16.12.5 with 16.12.7: an implication without a match is true, and not, or
// and and treat it as true. It is false only at ticks 4 and 5, and true for want of a
// match at ticks 0 to 3.
// One result per tick and assertion: P for a pass, F for a fail.
module vacuous_implication_operands;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r[3];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not (a |-> b)) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) (a |-> b) or c) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};
  assert property (@(posedge clk) (a |-> b) and c) r[2] = {r[2], "P"}; else r[2] = {r[2], "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("not: %s", r[0]);
    $display("or: %s", r[1]);
    $display("and: %s", r[2]);
    $finish;
  end
endmodule
