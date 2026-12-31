// In obj.randomize() with, a bound can be a property of the object or a variable of the calling
// scope (18.7). lo is the object's, 1, and local::lo is the task's argument (18.7.1). and() == 15
// holds only if every selected element is 15.
module t;
  class C;
    rand bit [3:0] q[$] = {0, 0, 0, 0, 0};
    int lo = 1;
  endclass

  C c;

  task automatic show(int lo);
    int ret;
    bit failed;
    bit varies[5];
    repeat (100) begin
      ret = c.randomize() with { q[lo:local::lo].and() == 4'hF; };
      if (ret != 1) failed = 1;
      foreach (varies[i]) if (c.q[i] != 15) varies[i] = 1;
    end
    $write("[1:%0d] failed %0d, always 15:", lo, failed);
    foreach (varies[i]) if (!varies[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(3);
    show(1);
    show(0);
  end
endmodule
