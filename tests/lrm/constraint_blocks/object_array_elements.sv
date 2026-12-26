// The elements of an array of handles can be null or inactive one by one. The guard skips the null
// element. The inactive element keeps its value, and the constraint of its object does not apply
// (18.5.8, 18.5.12, 18.8).
module t;
  class Item;
    rand bit [3:0] v;
    constraint c { v < 8; }
  endclass

  class Outer;
    rand Item items[4];
    rand bit [3:0] x;
    constraint c {
      foreach (items[i]) if (items[i] != null && i != 2) items[i].v == i + 4;
      x == items[2].v;
    }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    foreach (o.items[i]) if (i != 1) o.items[i] = new;
    o.items[2].v = 13;
    o.items[2].rand_mode(0);
    ret = o.randomize();
    $display("returned %0d: %0d %0d %0d, x=%0d", ret,
             o.items[0].v, o.items[2].v, o.items[3].v, o.x);
    $display("still null: %b", o.items[1] == null);
  end
endmodule
