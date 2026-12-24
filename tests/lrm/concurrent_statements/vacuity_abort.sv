// 16.14.8 ab) to ae): an abort property is nonvacuous only if its operand is and the abort condition
// does not hold. Tick 1: nonvacuous. Ticks 2 and 3: aborted. Tick 4: vacuous operand.
// Each line prints the number of nonvacuous successes at ticks 1 to 4.
module top;
  bit clk, r, a, b;
  int t;
  int n[4][1:4];

  cover property (@(posedge clk) accept_on (r) (a |-> b)) n[0][t]++;
  cover property (@(posedge clk) sync_accept_on (r) (a |-> b)) n[1][t]++;
  cover property (@(posedge clk) reject_on (r) (a |-> b)) n[2][t]++;
  cover property (@(posedge clk) sync_reject_on (r) (a |-> b)) n[3][t]++;

  localparam bit [1:4] R = 4'b0110;
  localparam bit [1:4] A = 4'b1110;
  localparam bit [1:4] B = 4'b1010;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 4; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 4; t++) begin
      r = R[t]; a = A[t]; b = B[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("accept_on", 0);
    show("sync_accept_on", 1);
    show("reject_on", 2);
    show("sync_reject_on", 3);
  end
endmodule
