// 11.4.1: every index on the way to the target is evaluated once, also before a class handle.
module top;
  class Box;
    int cnt[4];
  endclass
  Box b[4];
  int fcalls, gcalls;
  function automatic int f();
    fcalls++;
    return fcalls;
  endfunction
  function automatic int g();
    gcalls++;
    return gcalls;
  endfunction
  initial begin
    for (int i = 0; i < 4; i++) b[i] = new;
    b[f()].cnt[g()] += 5;
    $display("f=%0d g=%0d cnt=%0d", fcalls, gcalls, b[1].cnt[1]);
  end
endmodule
