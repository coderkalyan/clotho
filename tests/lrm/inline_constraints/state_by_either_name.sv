// A rand variable that is not random in the call is a state variable, however the block names
// it: an inactive property, element, size or randc variable of the object, one of another
// object of the call, one wider than the others of the constraint, and the size of an array
// of handles of an object that the call does not randomize (18.3, 18.4, 18.7, 18.8, 18.11).
module t;
  class Inner;
    rand bit [7:0] v;
    rand bit [99:0] wide;
  endclass

  class C;
    rand bit [7:0] x;
    rand bit [7:0] q[];
    rand bit [7:0] y;
    rand bit [99:0] wide;
    randc bit [2:0] z;
    rand Inner i;
    // randomize(x) leaves every other property of the object a state variable.
    function int element_by_local(); return this.randomize(x) with { x == local::q[1]; }; endfunction
    function int element_by_name(); return this.randomize(x) with { x == q[1]; }; endfunction
    function int size_by_local(); return this.randomize(x) with { x == local::q.size(); }; endfunction
    function int scalar_by_local(); return this.randomize(x) with { x == local::y; }; endfunction
    function int cyclic_by_local(); return this.randomize(x) with { x == local::z; }; endfunction
    function int wide_by_local(); return this.randomize(x) with { x == local::wide[7:0]; }; endfunction
  endclass

  class Holder;
    rand Inner q[$];
    function int size_of_own(C c);
      return c.randomize() with { x == local::q.size(); };
    endfunction
  endclass

  C c;
  Holder h;
  Inner other, apart;
  int ret;

  initial begin
    c = new;
    c.q = new[3];
    c.q[1] = 44;
    c.y = 9;
    c.z = 5;
    c.wide = 100'h8_0000_0000_0000_0000_0000_0021;
    ret = c.element_by_local();
    $display("element, local: %0d, %0d", ret, c.x);
    ret = c.element_by_name();
    $display("element, name: %0d, %0d", ret, c.x);
    ret = c.size_by_local();
    $display("size: %0d, %0d", ret, c.x);
    ret = c.scalar_by_local();
    $display("scalar: %0d, %0d", ret, c.x);
    ret = c.cyclic_by_local();
    $display("randc: %0d, %0d", ret, c.x);
    ret = c.wide_by_local();
    $display("wide: %0d, %0d", ret, c.x);

    c.i = new;
    c.i.v = 7;
    c.i.wide = 100'h17;
    c.i.v.rand_mode(0);
    c.i.wide.rand_mode(0);
    other = c.i;
    ret = c.randomize() with { x == other.v; };
    $display("contained: %0d, %0d, %0d", ret, c.x, c.i.v);
    ret = c.randomize() with { x == other.wide[7:0]; };
    $display("contained, wide: %0d, %0d", ret, c.x);
    apart = new;
    apart.wide = 100'h8_0000_0000_0000_0000_0000_0029;
    ret = c.randomize() with { x == apart.wide[7:0]; };
    $display("apart, wide: %0d, %0d", ret, c.x);

    h = new;
    repeat (3) begin
      apart = new;
      h.q.push_back(apart);
    end
    c.i = null;
    ret = c.randomize() with { x == h.q.size(); };
    $display("handles, handle: %0d, %0d", ret, c.x);
    ret = h.size_of_own(c);
    $display("handles, local: %0d, %0d", ret, c.x);
  end
endmodule
