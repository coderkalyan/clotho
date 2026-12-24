// 16.14.8 v) to y): until and s_until are nonvacuous if either operand is at some tick up to the end;
// until_with and s_until_with only if the left operand is.
// Tick 2: left nonvacuous, right holds at once. Tick 3: only right nonvacuous, ends at tick 4.
// Tick 5: both nonvacuous, ends at tick 6. The attempts of ticks 1, 4 and 6 are vacuous.
// Each line prints the number of nonvacuous successes at ticks 1 to 6.
module top;
  bit clk, a, b, c, d;
  int t;
  int n[4][1:6];

  cover property (@(posedge clk) (a |-> b) until (c |-> d)) n[0][t]++;
  cover property (@(posedge clk) (a |-> b) s_until (c |-> d)) n[1][t]++;
  cover property (@(posedge clk) (a |-> b) until_with (c |-> d)) n[2][t]++;
  cover property (@(posedge clk) (a |-> b) s_until_with (c |-> d)) n[3][t]++;

  localparam bit [1:6] A = 6'b010010;
  localparam bit [1:6] B = 6'b010010;
  localparam bit [1:6] C = 6'b001010;
  localparam bit [1:6] D = 6'b000000;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 6; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 6; t++) begin
      a = A[t]; b = B[t]; c = C[t]; d = D[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("until", 0);
    show("s_until", 1);
    show("until_with", 2);
    show("s_until_with", 3);
  end
endmodule
