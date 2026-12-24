// 16.14.8 q), r): always[m:n] p and s_always[m:n] p are nonvacuous if p is at any tick of the range.
// Each line prints the number of nonvacuous successes at ticks 1 to 5.
module top;
  bit clk, a;
  int t;
  int n[2][1:5];

  cover property (@(posedge clk) always [0:1] (a |-> a)) n[0][t]++;
  cover property (@(posedge clk) s_always [0:1] (a |-> a)) n[1][t]++;

  localparam bit [1:5] A = 5'b00100;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 5; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 5; t++) begin
      a = A[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("always", 0);
    show("s_always", 1);
  end
endmodule
