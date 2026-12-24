// 16.14.1, 16.14.3: an implication whose antecedent matches twice has one result per attempt.
// Attempts begin at ticks 1, 5, 9 and 13. Their consequents are 11, 10, 01 and 00.
module top;
  bit clk, a, ok;
  int t;
  int n[3][1:16];

  assert property (@(posedge clk) (a ##[1:2] 1'b1) |=> ok) n[0][t]++; else n[1][t]++;
  cover property (@(posedge clk) (a ##[1:2] 1'b1) |=> ok) n[2][t]++;

  localparam bit [1:16] A  = 16'b1000_1000_1000_1000;
  localparam bit [1:16] OK = 16'b0011_0010_0001_0000;

  task show(string name, int k);
    $write("%s: ", name);
    for (int i = 1; i <= 16; i++) $write("%0d", n[k][i]);
    $write("\n");
  endtask

  initial begin
    $assertvacuousoff;
    for (t = 1; t <= 16; t++) begin
      a = A[t]; ok = OK[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    show("assert pass", 0);
    show("assert fail", 1);
    show("cover", 2);
  end
endmodule
