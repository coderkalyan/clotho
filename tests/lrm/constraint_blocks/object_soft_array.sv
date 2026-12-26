// In an array of handles, the later element in the order of foreach has the higher soft priority
// (18.5.13.1; question 4 of soft-details).
module t;
  class Item;
    int preferred;
    rand bit [3:0] v;
    constraint c { soft v == preferred; }
    function new(int preferred);
      this.preferred = preferred;
    endfunction
  endclass

  class Outer;
    rand Item items[3];
    constraint equal {
      items[0].v == items[1].v;
      items[1].v == items[2].v;
    }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    foreach (o.items[i]) o.items[i] = new(i + 5);
    ret = o.randomize();
    $display("returned %0d: %0d %0d %0d", ret, o.items[0].v, o.items[1].v, o.items[2].v);
  end
endmodule
