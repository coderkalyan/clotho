// 8.23: a static property named through its class can be triggered off, also
// when an object's handle is used to write it.
class Counter;
  static int count;
endclass

module top;
  Counter c = new;

  always @(Counter::count) $display("change at %0d", $time);

  initial begin
    #1 Counter::count = 1;
    #1 c.count = 2;
  end
endmodule
