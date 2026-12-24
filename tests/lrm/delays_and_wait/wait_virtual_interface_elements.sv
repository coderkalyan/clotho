// 9.4.2, 9.4.3, 25.9: a condition on an element of a queue of an interface instance, or
// on the size of an inner queue, is evaluated again whatever operation changes it
// through a virtual interface. Each operation has a queue of its own, and v[1] refers
// to the second instance.
`timescale 1ns/1ns
interface Bus;
  int written [$] = {1, 2};
  int inserted [$] = {1, 2};
  int pushed [$] = {1, 2};
  int sorted [$] = {3, 1, 2};
  int nested [$][$] = '{ {1} };
endinterface

module top;
  Bus b0 ();
  Bus b1 ();
  virtual Bus v [2];
  initial begin
    v[0] = b0;
    v[1] = b1;
    #1 v[1].written[1] = 5;
    #1 v[1].inserted.insert(1, 5);
    #1 v[1].pushed.push_front(5);
    #1 v[1].sorted.sort();
    #1 v[1].nested[0].push_back(5);
  end
  initial wait (b1.written[1] == 5) $display("element %0d", $time);
  initial wait (b1.inserted[1] == 5) $display("insert %0d", $time);
  initial wait (b1.pushed[0] == 5) $display("push_front %0d", $time);
  initial wait (b1.sorted[0] == 1) $display("sort %0d", $time);
  initial wait (b1.nested[0].size() == 2) $display("inner push %0d", $time);
endmodule
