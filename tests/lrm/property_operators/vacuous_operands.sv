// 16.12.3 with 16.12.6 and 16.12.16: an if with a false condition and a case without a
// matching item are true, so their negation is false. The operand is false only at
// ticks 4 and 5, and true for want of a match at ticks 0 to 3.
// One result per tick and assertion: P for a pass, F for a fail.
module vacuous_operands;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  wire a = A[n], b = B[n];
  string r[2];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not (if (a) b)) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) not (case (a) 1'b1: b; endcase)) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("not if: %s", r[0]);
    $display("not case: %s", r[1]);
    $finish;
  end
endmodule
