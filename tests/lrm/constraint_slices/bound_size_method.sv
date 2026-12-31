// The size that the call chooses for q is state in the constraints on its elements (18.4,
// 18.5.7.2, ruling), so q.size() can be in a bound of a slice of q. and() == 15 holds only if
// every selected element is 15.
module t;
  class C;
    rand bit [3:0] q[$] = {0, 0};
    int count;
    constraint size { q.size() == count; }
    constraint c { q[q.size()-2:$].and() == 4'hF; }
  endclass

  C c;

  task automatic show(int count);
    bit failed;
    bit varies[8];
    c.count = count;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < c.q.size(); i++) if (c.q[i] != 15) varies[i] = 1;
    end
    $write("size %0d: failed %0d, always 15:", c.q.size(), failed);
    for (int i = 0; i < c.q.size(); i++) if (!varies[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(5);
    show(1);
    show(3);
  end
endmodule
