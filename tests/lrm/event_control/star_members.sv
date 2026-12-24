// 9.4.2.2 with 25.9, by ruling: @* waits for a class property that the statement
// reads through a handle and for the handle, and likewise for a member of a
// virtual interface and the virtual interface. A null handle does not stop @*,
// which then waits for the handle.
interface bus_if;
  int data = 0;
endinterface

class Item;
  int x;
  int z;
endclass

module top;
  bus_if a();
  bus_if b();
  virtual bus_if v = a;
  Item o = new;
  Item other = new;
  Item late;
  int from_object, from_late, from_bus, in_body, woke = 0;

  always @* begin
    from_object = o.x;
    $display("object at %0d", $time);
  end

  always @* begin
    from_late = late.x;
    $display("handle that was null at %0d", $time);
  end

  always @* begin
    from_bus = v.data;
    $display("virtual interface at %0d", $time);
  end

  initial begin
    @* in_body = o.x;
    woke = $time;
  end

  initial begin
    other.x = 1;
    b.data = 1;
    #1 o.x = 1;       // t=1
    #1 o.z = 1;       // not read
    #1 o = other;     // t=3, x is equal
    #1 late = new;    // t=4
    #1 late.x = 2;    // t=5
    #1 a.data = 1;    // t=6
    #1 v = b;         // t=7, data is equal
    #1 a.data = 2;    // no longer v's instance
    #1 b.data = 2;    // t=9
    #1 $display("object, @* in a body: %0d", woke);
  end
endmodule
