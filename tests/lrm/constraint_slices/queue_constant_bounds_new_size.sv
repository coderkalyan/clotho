// A queue slice with constant bounds is also cut at the last element (7.10.1), and that is the
// last element of the size that the call chooses (18.4, 18.5.7.2).
module t;
  class C;
    rand bit [3:0] q[$];
    int count;
    constraint size { q.size() == count; }
    constraint c { q[2:3].and() == 4'hF; }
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
    show(3);
    show(2);
  end
endmodule
