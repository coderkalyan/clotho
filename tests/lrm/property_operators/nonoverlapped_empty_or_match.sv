// 16.12.7: with an antecedent that admits an empty and a nonempty match, the
// consequent of |=> must hold at the current tick, and also at the next one if a
// holds. The attempts from ticks 1, 2 and 3 fail: the first because of the
// nonempty match, the other two because of the empty one.
module nonoverlapped_empty_or_match;
  bit clk;
  int n;  // the current tick
  logic [0:6] A = 7'b1101010;
  logic [0:6] B = 7'b1100111;
  wire a = A[n], b = B[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a[*0:1] |=> b) pass++; else fail++;

  initial begin
    repeat (14) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
