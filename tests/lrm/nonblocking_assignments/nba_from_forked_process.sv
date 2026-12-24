// 10.4.2, 4.5, 9.3.2: the end of a forked process neither performs nor cancels the
// update it scheduled, and join resumes the parent before the NBA region. A process
// spawned by join_none schedules updates as any other after its parent has ended.
module top;
  logic clk = 1'b0;
  int q1 = 0;
  int q2 = 0;
  int r1 = 0;
  int r2 = 0;

  initial begin
    #1 clk = 1'b1;
    #1 clk = 1'b0;
    #1 clk = 1'b1;
  end

  initial begin
    fork
      repeat (2) begin
        @(posedge clk);
        q1 <= q1 + 1;
      end
      repeat (2) begin
        @(posedge clk);
        q2 <= q2 + 2;
      end
    join
    $display("joined %0d %0d", q1, q2);
    #1 $display("later %0d %0d", q1, q2);
    $display("parent ended, at once %0d", r1);
    $display("parent ended, after a delay %0d", r2);
  end

  initial
    fork
      r1 <= 5;
      #1 r2 <= 6;
    join_none
endmodule
