// The variables of a fork, and those of the task around it, exist as long as the forked
// processes. The calls run after the task has returned and use the values of their own
// iteration (6.21, 9.3.2, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    int ret;
  endclass

  C c[3];

  task automatic start(int base);
    for (int i = 0; i < 3; i++)
      fork
        automatic int k = i;
        #1 c[k].ret = c[k].randomize() with { x == base + k; };
      join_none
  endtask

  initial begin
    foreach (c[i]) c[i] = new;
    start(100);
    #2;
    foreach (c[i]) $display("%0d: %0d, %0d", i, c[i].ret, c[i].x);
  end
endmodule
