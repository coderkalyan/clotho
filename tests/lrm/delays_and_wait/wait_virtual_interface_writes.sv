// 9.4.2, 9.4.3, 25.9: a condition on a container of an interface instance is evaluated
// again whatever operation changes the container through a virtual interface, here an
// element of an array of handles that refers to the second instance.
`timescale 1ns/1ns
interface Bus;
  int q [$];
  int d [];
  int aa [int];
endinterface

module top;
  Bus b0 ();
  Bus b1 ();
  virtual Bus v [2];
  initial begin
    v[0] = b0;
    v[1] = b1;
    #1 v[1].q.push_back(5);
    #1 v[1].q.delete();
    #1 v[1].q = '{1, 2};
    #1 void'(v[1].q.pop_front());
    #1 v[1].d = new[2];
    #1 v[1].aa[7] = 1;
    #1 v[1].aa.delete(7);
  end
  initial begin
    wait (b1.q.size() == 1) $display("push %0d", $time);
    wait (b1.q.size() == 0) $display("delete %0d", $time);
    wait (b1.q.size() == 2) $display("assign %0d", $time);
    wait (b1.q.size() == 1) $display("pop %0d", $time);
  end
  initial wait (b1.d.size() == 2) $display("new %0d", $time);
  initial begin
    wait (b1.aa.num() == 1) $display("insert %0d", $time);
    wait (b1.aa.num() == 0) $display("remove %0d", $time);
  end
endmodule
