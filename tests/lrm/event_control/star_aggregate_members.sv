// 9.4.2.2, by ruling: @* waits for a property that is read through a handle, here
// a member of a structure property and an element of an array property. Writing
// the whole aggregate changes them too. Only what is read changes value, so the
// output does not depend on whether a change of the rest would count.
typedef struct {
  int f;
  int g;
} pair_t;

class Item;
  pair_t s;
  int a [2];
endclass

module top;
  Item o = new;
  Item p = new;
  int y;

  always @* begin
    y = o.s.f + o.a[1];
    $display("y=%0d at %0d", y, $time);
  end

  initial begin
    #1 o.s.f = 5;
    #1 o.a[1] = 2;
    #1 o.s = p.s;  // f from 5 to 0
    #1 o.a = p.a;  // a[1] from 2 to 0
  end
endmodule
