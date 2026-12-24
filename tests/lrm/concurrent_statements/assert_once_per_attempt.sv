// 16.14.1: an attempt that could match at two ticks executes one action, when its result is known.
module top;
  bit clk, b, done;

  task tick(bit vb);
    b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) disable iff (done) ##[1:2] b)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    tick(0);
    tick(1);  // attempt of tick 1 passes
    tick(1);  // attempt of tick 2 passes; tick 1 is already done
    tick(0);
    tick(0);  // attempt of tick 3 fails
    tick(0);  // attempt of tick 4 fails
    done = 1;  // no result for the attempts still in progress
  end
endmodule
