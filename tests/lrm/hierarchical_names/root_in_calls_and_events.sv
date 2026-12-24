// 23.6: $root may precede a task, a function and an event name, not only a value.
module child;
  initial begin
    #1;
    $root.top.t(4);
    $display("function %0d", $root.top.f(5));
    -> $root.top.e;
  end
endmodule

module top;
  int total;
  event e;
  child c();

  task t(input int n);
    total = n;
  endtask

  function int f(input int n);
    return total + n;
  endfunction

  initial begin
    @($root.top.e);
    $display("event");
  end
endmodule
