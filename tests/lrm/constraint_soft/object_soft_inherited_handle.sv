// An object whose handle the derived class declares has a higher soft priority than one whose handle
// is inherited (18.5.13.1; question 4 of soft-details).
module t;
  class Item;
    int preferred;
    rand bit [3:0] v;
    constraint c { soft v == preferred; }
    function new(int preferred);
      this.preferred = preferred;
    endfunction
  endclass

  class Base;
    rand Item inherited;
  endclass

  class Outer extends Base;
    rand Item own;
    constraint equal { inherited.v == own.v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inherited = new(1);
    o.own = new(2);
    ret = o.randomize();
    $display("returned %0d: %0d %0d", ret, o.inherited.v, o.own.v);
  end
endmodule
