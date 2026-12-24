// 20.11, 12.4.2.1: Kill flushes the queued violation reports of every process, not only of the
// calling one, and lets no new one be queued.
module top;
  bit x, y;
  event kill_now;

  initial begin
    #1 x = 1;
    y = 1;
    unique if (x) $display("before: first");
    else if (y) $display("before: second");
    -> kill_now;
    #1;
    unique if (x) $display("after: first");
    else if (y) $display("after: second");
  end

  initial begin
    @(kill_now);
    $assertcontrol(5, 32);
  end
endmodule
