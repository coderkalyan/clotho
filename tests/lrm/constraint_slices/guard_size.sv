// The size of a random array is chosen before the constraints on its elements (ruling, 18.4), so
// it is state in a guard for a slice (18.5.12). The slice is constrained if it fits in the
// array of the new size, and otherwise causes no error.
module t;
  class C;
    rand bit [3:0] d[];
    int count;
    int p = 2;
    constraint size { d.size() == count; }
    constraint c { if (p + 2 <= d.size()) d[p +: 2].and() == 4'hF; }
  endclass

  C c;

  task automatic show(int count);
    bit failed;
    bit varies[8];
    c.count = count;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < c.d.size(); i++) if (c.d[i] != 15) varies[i] = 1;
    end
    $write("size %0d: failed %0d, always 15:", c.d.size(), failed);
    for (int i = 0; i < c.d.size(); i++) if (!varies[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(5);
    show(3);
    show(4);
    show(0);
  end
endmodule
