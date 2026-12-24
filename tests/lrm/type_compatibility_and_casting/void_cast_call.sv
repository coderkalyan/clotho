// void'(call) makes the call and discards its value, for user functions and built-in methods.
module top;
  int calls = 0;
  int q [$] = '{1, 2, 3};
  function int bump(int by);
    calls += by;
    return calls;
  endfunction
  initial begin
    void'(bump(2));
    void'(bump(3));
    $display("calls %0d", calls);
    void'(q.pop_front());
    $display("size %0d first %0d", q.size(), q[0]);
  end
endmodule
