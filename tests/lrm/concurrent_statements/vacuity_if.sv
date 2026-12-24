// 16.14.8 g): if is nonvacuous if the condition is true and its property is nonvacuous; with an else,
// the chosen branch decides. The condition is true at ticks 1 and 2; the first branch is nonvacuous
// at ticks 1 and 4, the second at ticks 2 and 3.
// Each line prints the number of nonvacuous successes at ticks 1 to 4.
module top;
  bit clk, a, b, c;
  int t;
  int n[2][1:4];

  cover property (@(posedge clk) if (a) (b |-> b)) n[0][t]++;
  cover property (@(posedge clk) if (a) (b |-> b) else (c |-> c)) n[1][t]++;

  localparam bit [1:4] A = 4'b1100;
  localparam bit [1:4] B = 4'b1001;
  localparam bit [1:4] C = 4'b0110;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 4; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 4; t++) begin
      a = A[t]; b = B[t]; c = C[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("if", 0);
    show("if else", 1);
  end
endmodule
