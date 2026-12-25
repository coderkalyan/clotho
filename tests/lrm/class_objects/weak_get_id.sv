// 8.30.5: the identification value of an object is nonzero, stays the same,
// does not depend on the class of the handle, and differs from that of every
// other object, a shallow copy and one of another class included.
class Base;
  int x;
endclass

class Derived extends Base;
  int y;
endclass

class Other;
  int x;
endclass

module top;
  typedef weak_reference #(Base) base_ref;
  typedef weak_reference #(Derived) derived_ref;
  typedef weak_reference #(Other) other_ref;
  Derived d, copy;
  Base b;
  Other o;
  longint id;
  int count[longint];
  initial begin
    d = new;
    b = d;
    copy = new d;
    o = new;
    id = derived_ref::get_id(d);
    $display("nonzero %0d", id != 0);
    d.x = 5;
    #1;
    $display("stable %0d", derived_ref::get_id(d) == id);
    $display("as Base %0d %0d", base_ref::get_id(d) == id, base_ref::get_id(b) == id);
    count[id] = 1;
    count[derived_ref::get_id(copy)] = 1;
    count[other_ref::get_id(o)] = 1;
    $display("distinct %0d", count.num());
  end
endmodule
