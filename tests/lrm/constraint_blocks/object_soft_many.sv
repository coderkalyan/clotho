// 80 soft constraints in one call, of which 40 are discarded: each of the 40 objects still takes the
// value of the highest one that its hard constraint allows. The hard constraints of the container
// link all objects and contradict none of these values (18.5.13.1, 18.3).
module t;
  class Item;
    bit [3:0] banned;
    rand bit [3:0] v;
    constraint c { v != banned; soft v == 1; soft v == 2; }
  endclass

  class Outer;
    rand Item items[40];
    constraint linked { foreach (items[i]) if (i > 0) items[i].v + items[i-1].v < 8; }
  endclass

  Outer o;
  int ret, wrong;

  initial begin
    o = new;
    foreach (o.items[i]) begin
      o.items[i] = new;
      o.items[i].banned = i % 3 == 0 ? 2 : 0;
    end
    ret = o.randomize();
    foreach (o.items[i])
      if (o.items[i].v != (i % 3 == 0 ? 1 : 2)) wrong++;
    $display("returned %0d, wrong: %0d", ret, wrong);
  end
endmodule
