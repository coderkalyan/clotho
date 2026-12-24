// 15.5.1, 4.5: an event triggered in an action block wakes a design process once, in the same time
// step, after the NBA updates.
module top;
  bit clk, a;
  int q, n1, n2, t1, t2, q1, q2;
  event e1, e2;

  always @(posedge clk) q <= q + 1;

  assert property (@(posedge clk) a) begin
    -> e1;
    ->> e2;
  end else $display("fail");

  always @(e1) begin n1++; t1 = $time; q1 = q; end
  always @(e2) begin n2++; t2 = $time; q2 = q; end

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
    $display("-> count=%0d time=%0d q=%0d", n1, t1, q1);
    $display("->> count=%0d time=%0d q=%0d", n2, t2, q2);
  end
endmodule
