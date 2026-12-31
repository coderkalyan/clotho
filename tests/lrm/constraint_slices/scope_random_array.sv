// In std::randomize() with, the arguments are random and all other variables are state (18.12.1).
// The call chooses the size of the local array d, and the task's argument p selects the slice.
// and() == 15 holds only if every selected element is 15.
module t;
  task automatic show(int count, int p);
    bit [3:0] d[];
    int ret;
    bit failed;
    bit varies[8];
    repeat (100) begin
      ret = std::randomize(d) with { d.size() == count; d[p +: 2].and() == 4'hF; };
      if (ret != 1) failed = 1;
      for (int i = 0; i < d.size(); i++) if (d[i] != 15) varies[i] = 1;
    end
    $write("size %0d: failed %0d, always 15:", d.size(), failed);
    for (int i = 0; i < d.size(); i++) if (!varies[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    show(5, 3);
    show(4, 0);
  end
endmodule
