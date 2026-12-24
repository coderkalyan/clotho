// 16.12.22: legal neighbours of the sequences that the illegal designs use as
// properties. Each admits a nonempty match and no empty one.
module top;
  bit clk, start, a, b;
  int f_bare, f_strong, f_intersect, f_fusion, f_operand;

  assert property (@(posedge clk) start |-> a[*1:2]) else f_bare++;
  assert property (@(posedge clk) start |-> strong(a[*1:2])) else f_strong++;
  assert property (@(posedge clk) start |-> (a ##1 a) intersect (a ##1 b)) else f_intersect++;
  assert property (@(posedge clk) start |-> a[*1] ##0 b) else f_fusion++;
  assert property (@(posedge clk) start |-> a[*1:2] until b) else f_operand++;

  // Three ticks with a and b constant; the attempts start at the first.
  task run(string what, bit value);
    f_bare = 0;
    f_strong = 0;
    f_intersect = 0;
    f_fusion = 0;
    f_operand = 0;
    a = value;
    b = value;
    for (int i = 0; i < 3; i++) begin
      start = (i == 0);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: bare=%0d strong=%0d intersect=%0d fusion=%0d operand=%0d",
             what, f_bare, f_strong, f_intersect, f_fusion, f_operand);
  endtask

  initial begin
    run("failures with a and b high", 1'b1);
    run("failures with a and b low", 1'b0);
    $finish;
  end
endmodule
