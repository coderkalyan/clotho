module top;
  int calls = 0;
  function int tick();
    calls = calls + 1;
    return calls;
  endfunction
  task show(input int a);
    $display("a=%0d again a=%0d", a, a);
  endtask
  initial begin
    show(tick());
    $display("calls=%0d", calls);
  end
endmodule
