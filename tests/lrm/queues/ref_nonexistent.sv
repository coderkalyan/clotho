// 13.5.2, 7.10.1: a nonexistent element can be passed by reference. The formal starts
// with the value a read gives and is detached from the queue, also for index $+1:
// passing a reference is not a write.
module top;
  int q[$] = {1};

  function automatic void set(string tag, ref int r);
    $write("%s starts %0d", tag, r);
    r = 5;
    $write(" then %0d", r);
  endfunction

  initial begin
    set("far", q[5]);
    $display(", queue %0d: %0d", q.size(), q[0]);
    set("next", q[$+1]);
    $display(", queue %0d: %0d", q.size(), q[0]);
  end
endmodule
