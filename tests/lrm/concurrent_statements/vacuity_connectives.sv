// 16.14.8 e), f), z), aa): or, and and iff are nonvacuous if either operand is; implies only if the left
// one is true and nonvacuous and the right one is nonvacuous.
// The left operand is vacuous at ticks 1 to 3, true at 4 to 6 and false at 7 to 9; the right one is
// vacuous, true and false in turn. Each line prints the nonvacuous successes at ticks 1 to 9.
module top;
  bit clk, a, b, c, d;
  int t;
  int n[4][1:9];

  cover property (@(posedge clk) (a |-> b) or (c |-> d)) n[0][t]++;
  cover property (@(posedge clk) (a |-> b) and (c |-> d)) n[1][t]++;
  cover property (@(posedge clk) (a |-> b) iff (c |-> d)) n[2][t]++;
  cover property (@(posedge clk) (a |-> b) implies (c |-> d)) n[3][t]++;

  localparam bit [1:9] A = 9'b000_111_111;
  localparam bit [1:9] B = 9'b000_111_000;
  localparam bit [1:9] C = 9'b011_011_011;
  localparam bit [1:9] D = 9'b010_010_010;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 9; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 9; t++) begin
      a = A[t]; b = B[t]; c = C[t]; d = D[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("or", 0);
    show("and", 1);
    show("iff", 2);
    show("implies", 3);
  end
endmodule
