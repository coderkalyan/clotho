// 16.12.10: nexttime[n] p and s_nexttime[n] p evaluate p at the last of the next
// n ticks only. No limit is set on n, so one index is above 64.
module top;
  bit clk, start, a;
  int pass_3, fail_3, pass_s2, fail_s2, pass_70, fail_70;

  assert property (@(posedge clk) start |-> nexttime [3] a) else fail_3++;
  cover property (@(posedge clk) start and (nexttime [3] a)) pass_3++;
  assert property (@(posedge clk) start |-> s_nexttime [2] a) else fail_s2++;
  cover property (@(posedge clk) start and (s_nexttime [2] a)) pass_s2++;
  assert property (@(posedge clk) start |-> nexttime [70] a) else fail_70++;
  cover property (@(posedge clk) start and (nexttime [70] a)) pass_70++;

  // The attempt starts at tick 0, and a is high at one tick only.
  task run(int high_at);
    pass_3 = 0;
    fail_3 = 0;
    pass_s2 = 0;
    fail_s2 = 0;
    pass_70 = 0;
    fail_70 = 0;
    for (int i = 0; i < 75; i++) begin
      start = (i == 0);
      a = (i == high_at);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("high at tick %0d, nexttime [3]: pass=%0d fail=%0d", high_at, pass_3, fail_3);
    $display("high at tick %0d, s_nexttime [2]: pass=%0d fail=%0d", high_at, pass_s2, fail_s2);
    $display("high at tick %0d, nexttime [70]: pass=%0d fail=%0d", high_at, pass_70, fail_70);
  endtask

  initial begin
    run(2);
    run(3);
    run(70);
    $finish;
  end
endmodule
