// 16.14.8 af): a case is vacuous if no item matches and there is no default, or if the chosen
// property is vacuous. The item is chosen at ticks 1 and 2; its property is nonvacuous at ticks 1
// and 4, that of the default at ticks 2 and 3.
// Each line prints the number of nonvacuous successes at ticks 1 to 4.
module top;
  bit clk, s, a, b;
  int t;
  int n[2][1:4];

  cover property (@(posedge clk) case (s) 1'b1: a |-> a; endcase) n[0][t]++;
  cover property (@(posedge clk) case (s) 1'b1: a |-> a; default: b |-> b; endcase) n[1][t]++;

  localparam bit [1:4] S = 4'b1100;
  localparam bit [1:4] A = 4'b1001;
  localparam bit [1:4] B = 4'b0110;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 4; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 4; t++) begin
      s = S[t]; a = A[t]; b = B[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("case", 0);
    show("case with default", 1);
  end
endmodule
