// 9.4.2: a method call is reevaluated when a member the method references
// changes, and is an event only if its result changes.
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

  always @(m.tens()) $display("change at %0d", $time);

  initial begin
    #1 m.raw = 5;   // 0
    #1 m.raw = 12;  // 1
    #1 m.raw = 19;  // 1
    #1 m.raw = 20;  // 2
  end
endmodule
