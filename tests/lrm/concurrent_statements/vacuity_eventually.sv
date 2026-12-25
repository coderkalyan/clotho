// 16.14.8 s) to u): each eventually form is nonvacuous if p is nonvacuous at some tick up to the one
// where it holds. The attempt of tick 2 fails p there and holds vacuously at tick 3.
// Each line prints the number of nonvacuous successes at ticks 1 to 4.
module top;
  bit clk, a, b;
  int t;
  int n[3][1:4];

  cover property (@(posedge clk) s_eventually (a |-> b)) n[0][t]++;
  cover property (@(posedge clk) s_eventually [0:1] (a |-> b)) n[1][t]++;
  cover property (@(posedge clk) eventually [0:1] (a |-> b)) n[2][t]++;

  localparam bit [1:4] A = 4'b0101;
  localparam bit [1:4] B = 4'b0001;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 4; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 4; t++) begin
      a = A[t]; b = B[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("s_eventually", 0);
    show("s_eventually[0:1]", 1);
    show("eventually[0:1]", 2);
  end
endmodule
