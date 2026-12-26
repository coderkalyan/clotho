// foreach goes over an array of handles and can relate the variables of neighbors. Four increasing
// values of 2 bits have one solution (18.5.7.1, 18.5.8).
module t;
  class Item;
    rand bit [1:0] v;
  endclass

  class Outer;
    rand Item items[4];
    constraint c { foreach (items[i]) if (i < 3) items[i].v < items[i + 1].v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    foreach (o.items[i]) o.items[i] = new;
    ret = o.randomize();
    $display("returned %0d: %0d %0d %0d %0d", ret,
             o.items[0].v, o.items[1].v, o.items[2].v, o.items[3].v);
  end
endmodule
