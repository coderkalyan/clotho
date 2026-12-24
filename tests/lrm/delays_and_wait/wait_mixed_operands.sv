// 9.4.3: with operands in two objects and in the module, a change of any one of them
// can make the condition true.
`timescale 1ns/1ns
module top;
  class Switch;
    bit on;
  endclass
  class Store;
    int q [$];
  endclass
  Switch x = new;
  Store y = new;
  logic g = 0;
  initial begin
    wait (x.on && y.q.size() > 0 && g) $display("g last %0d", $time);
    wait (!x.on && y.q.size() == 0 && !g) $display("queue last %0d", $time);
    wait (x.on && y.q.size() > 0 && g) $display("x last %0d", $time);
  end
  initial begin
    #1 x.on = 1;
    #1 y.q.push_back(1);
    #1 g = 1;
    #1 g = 0;
    #1 x.on = 0;
    #1 y.q.delete();
    #1 g = 1;
    #1 y.q.push_back(1);
    #1 x.on = 1;
  end
endmodule
