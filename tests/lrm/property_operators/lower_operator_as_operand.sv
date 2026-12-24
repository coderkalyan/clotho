// 16.12, Table 16-3: an operator that starts an operand, such as if or case, needs no
// parentheses after one that binds tighter, because nothing on its left competes
// for the operand. |-> does not start its operand and needs them.
// One result per tick and assertion: P for a pass, F for a fail.
module lower_operator_as_operand;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r[4];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not if (a) b) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) a or if (b) c) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};
  assert property (@(posedge clk) a implies case (b) 1'b1: c; endcase) r[2] = {r[2], "P"}; else r[2] = {r[2], "F"};
  assert property (@(posedge clk) a implies (b |-> c)) r[3] = {r[3], "P"}; else r[3] = {r[3], "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("not if: %s", r[0]);
    $display("or if: %s", r[1]);
    $display("implies case: %s", r[2]);
    $display("implies (implication): %s", r[3]);
    $finish;
  end
endmodule
