// Each method's delays use the unit of the design element that declares its
// class: microseconds in the base class, nanoseconds in the derived one.
`timescale 1ns / 1ns
package pk;
  timeunit 1us;
  timeprecision 1us;
  class waiter;
    virtual task pause();
      #2;
    endtask
  endclass
endpackage

module top;
  class longer extends pk::waiter;
    virtual task pause();
      super.pause();
      #3;
    endtask
  endclass

  longer d;
  pk::waiter w;
  initial begin
    d = new;
    w = d;
    w.pause();
    $display("%0d", $time);
  end
endmodule
