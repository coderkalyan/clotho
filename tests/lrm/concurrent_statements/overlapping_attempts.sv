// 16.14.5: a new attempt begins at every clock tick, also while earlier ones are in progress.
module top;
  bit clk, a, done;

  task tick(bit va);
    a = va;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) disable iff (done) ##2 a)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    tick(0);
    tick(0);
    tick(1);
    tick(0);
    tick(1);
    done = 1;  // no result for the attempts still in progress
  end
endmodule
