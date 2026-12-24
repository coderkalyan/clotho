module top;
  int calls = 0;
  function int tick();
    calls = calls + 1;
    return calls;
  endfunction
  task show(int a = tick());
    $display("a=%0d", a);
  endtask
  initial begin
    show(5);
    $display("calls=%0d", calls);
    show();
    $display("calls=%0d", calls);
  end
endmodule
