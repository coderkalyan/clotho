// 9.4.2.1 with 8.11: properties of several types named in a method without a
// handle, in one list.
typedef struct {
  int f;
  int g;
} pair_t;

class Item;
  pair_t s;
  bit flag;
  real r;
  string str;

  task watch();
    forever @(s.f or flag or r or str) $display("event at %0d", $time);
  endtask
endclass

module top;
  Item o = new;

  initial o.watch();

  initial begin
    #1 o.s.f = 1;    // t=1
    #1 o.flag = 1;   // t=2
    #1 o.r = 0.25;   // t=3
    #1 o.str = "a";  // t=4
    #1 o.s.g = 1;    // not in the list
  end
endmodule
