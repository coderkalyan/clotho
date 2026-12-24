// 13.5, 7.7, 7.6: copy-out to a dynamic array actual gives it the size and elements of the
// formal, whether the formal is a dynamic array or a queue.
module top;
  int d [];
  task automatic fill(output int a [], input int n);
    a = new[n];
    foreach (a[i])
      a[i] = (i + 1) * 10;
  endtask
  task automatic give(output int o [$]);
    o = '{1, 2, 3};
  endtask
  initial begin
    d = '{9};
    fill(d, 3);
    $display("dynamic formal %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    d = '{9, 9, 9, 9, 9};
    give(d);
    $display("queue formal %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    $finish;
  end
endmodule
