// When the call chooses the size of each row, $ in a slice of a row is the last index of that
// row's new size (18.4, 18.5.7.2, 7.10).
module t;
  class C;
    rand bit [3:0] q[2][$];
    int count[2];
    constraint sizes { foreach (q[i]) q[i].size() == count[i]; }
    constraint c { foreach (q[i]) q[i][$-1:$].and() == 4'hF; }
  endclass

  C c;

  task automatic show(int count_0, int count_1);
    bit failed;
    bit varies[2][8];
    c.count[0] = count_0;
    c.count[1] = count_1;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 2; i++)
        for (int j = 0; j < c.q[i].size(); j++) if (c.q[i][j] != 15) varies[i][j] = 1;
    end
    $write("sizes %0d %0d: failed %0d, always 15:", c.q[0].size(), c.q[1].size(), failed);
    for (int i = 0; i < 2; i++)
      for (int j = 0; j < c.q[i].size(); j++) if (!varies[i][j]) $write(" [%0d][%0d]", i, j);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(4, 2);
    show(1, 3);
  end
endmodule
