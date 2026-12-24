// 9.4.2: a change of a property is an event also when randomize() makes it. The
// constraint forces a value that differs from the initial one.
class Item;
  rand int x;
  constraint fixed { x == 7; }
endclass

module top;
  Item c = new;

  always @(c.x) $display("randomize at %0d", $time);

  initial #3 void'(c.randomize());
endmodule
