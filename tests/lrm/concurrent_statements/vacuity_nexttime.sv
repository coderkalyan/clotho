// 16.14.8 l) to o): each nexttime form is nonvacuous if p is nonvacuous at the tick it leads to.
// Each line prints the number of nonvacuous successes at ticks 1 to 6.
module top;
  bit clk, a;
  int t;
  int n[4][1:6];

  cover property (@(posedge clk) nexttime (a |-> a)) n[0][t]++;
  cover property (@(posedge clk) nexttime [2] (a |-> a)) n[1][t]++;
  cover property (@(posedge clk) s_nexttime (a |-> a)) n[2][t]++;
  cover property (@(posedge clk) s_nexttime [2] (a |-> a)) n[3][t]++;

  localparam bit [1:6] A = 6'b110100;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 6; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 6; t++) begin
      a = A[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("nexttime", 0);
    show("nexttime[2]", 1);
    show("s_nexttime", 2);
    show("s_nexttime[2]", 3);
  end
endmodule
