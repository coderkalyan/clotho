// A call in a process of a fork uses the automatic variables of the activation that forked
// it, with their values at the time of the call. Two activations run at the same time
// (6.21, 9.3.2, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    int ret;
  endclass

  task automatic run(C first, C second, int base);
    int n = base;
    fork
      begin
        #1 n = n + 5;
        #2 first.ret = first.randomize() with { x == n; };
      end
      begin
        #2 second.ret = second.randomize() with { x == n + base; };
      end
    join
  endtask

  C c[4];

  initial begin
    foreach (c[i]) c[i] = new;
    fork
      run(c[0], c[1], 100);
      run(c[2], c[3], 1000);
    join
    foreach (c[i]) $display("%0d: %0d, %0d", i, c[i].ret, c[i].x);
  end
endmodule
