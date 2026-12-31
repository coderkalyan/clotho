// The size of a random dynamic array is chosen before the constraints on its elements (18.4,
// 18.5.7.2), so a slice can select elements that did not exist before the call. d[1:2] has
// constant bounds, and d[p +: 2] a state base.
module t;
  class C;
    rand bit [3:0] d[] = '{0, 0};
    int count, p;
    constraint size { d.size() == count; }
    constraint zeros { d[1:2].or() == 0; }
    constraint ones { d[p +: 2].and() == 4'hF; }
  endclass

  C c;

  task automatic show(int count, int p);
    bit failed;
    bit not_15[8], not_0[8];
    c.count = count;
    c.p = p;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < c.d.size(); i++) begin
        if (c.d[i] != 15) not_15[i] = 1;
        if (c.d[i] != 0) not_0[i] = 1;
      end
    end
    $write("size %0d: failed %0d, always 15:", c.d.size(), failed);
    for (int i = 0; i < c.d.size(); i++) if (!not_15[i]) $write(" %0d", i);
    $write(", always 0:");
    for (int i = 0; i < c.d.size(); i++) if (!not_0[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(5, 3);
    show(7, 5);
  end
endmodule
