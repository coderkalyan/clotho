// 9.4.2: a method in an event expression is a function, not a task.
class Meter;
  int raw;

  function int tens();
    return raw / 10;
  endfunction

  task clear();
    raw = 0;
  endtask
endclass

module top;
  Meter m = new;

  always @(m.clear()) $display("change at %0d", $time);

  initial #1 m.raw = 12;
endmodule
