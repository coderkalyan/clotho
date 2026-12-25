// 16.12.7, 16.14.1: two attempts whose antecedents match at the same tick share a consequent
// evaluation, but each has its own result. Each line prints the number of actions at ticks 1 to 5.
module top;
  bit clk, a, b, p, q1, q2;
  bit no = 0;
  int t;
  int n[6][1:5];

  assert property (@(posedge clk) (a ##[1:2] b) |=> (p ##1 q1)) n[0][t]++; else n[1][t]++;
  assert property (@(posedge clk) (a ##[1:2] b) |=> (p ##1 q2)) n[2][t]++; else n[3][t]++;
  assert property (@(posedge clk) (a ##[1:2] b) |-> no) n[4][t]++; else n[5][t]++;

  localparam bit [1:5] A  = 5'b11000;
  localparam bit [1:5] B  = 5'b01100;
  localparam bit [1:5] P  = 5'b00110;
  localparam bit [1:5] Q1 = 5'b00001;
  localparam bit [1:5] Q2 = 5'b00011;

  task show(string name, int k);
    $write("%s: pass ", name);
    for (int i = 1; i <= 5; i++) $write("%0d", n[k][i]);
    $write(" fail ");
    for (int i = 1; i <= 5; i++) $write("%0d", n[k + 1][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 5; t++) begin
      a = A[t]; b = B[t]; p = P[t]; q1 = Q1[t]; q2 = Q2[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("first fails, second passes", 0);
    show("both pass", 2);
    show("fail one after the other", 4);
  end
endmodule
