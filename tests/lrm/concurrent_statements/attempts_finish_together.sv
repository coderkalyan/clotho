// 16.14.1, 16.14.3, 16.14.5: attempts that finish at the same tick each have a result of their own.
// Each line prints the number of actions at ticks 1 to 7.
module top;
  bit clk, a, b, x, late;
  bit yes = 1, no = 0;
  int t;
  int n[5][1:7];

  assert property (@(posedge clk) (a ##[1:3] b) |-> no) else n[0][t]++;
  cover property (@(posedge clk) (a ##[1:3] b) |-> yes) n[1][t]++;
  cover property (@(posedge clk) (a ##[1:3] b) |-> (s_eventually late)) n[2][t]++;
  cover sequence (@(posedge clk) a ##[1:3] b) n[3][t]++;
  assert property (@(posedge clk) always x) else n[4][t]++;

  localparam bit [1:7] A    = 7'b1110000;
  localparam bit [1:7] B    = 7'b0001000;
  localparam bit [1:7] X    = 7'b1110111;
  localparam bit [1:7] LATE = 7'b0000001;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 7; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 7; t++) begin
      a = A[t]; b = B[t]; x = X[t]; late = LATE[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("failures of an implication", 0);
    show("cover, last antecedent match possible", 1);
    show("cover, consequents end together", 2);
    show("cover sequence", 3);
    show("failures of always", 4);
  end
endmodule
