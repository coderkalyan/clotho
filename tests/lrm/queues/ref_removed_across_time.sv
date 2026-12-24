// 7.10.3, 13.5.2: an element that another process removes while a suspended task holds
// a reference to it lives on for the task, out of reach of the queue.
module top;
  int q[$] = {10, 20, 30};

  task automatic hold(ref int r);
    #2 $display("holds %0d", r);
    r = 99;
    $display("then %0d", r);
  endtask

  initial begin
    hold(q[0]);
    $display("%0d: %0d %0d", q.size(), q[0], q[1]);
  end

  initial #1 void'(q.pop_front());
endmodule
