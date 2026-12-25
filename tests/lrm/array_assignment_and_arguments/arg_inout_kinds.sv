module top;
  int d [];
  int q [$];
  task automatic grow_dynamic(inout int o []);
    foreach (o[i])
      o[i] += 1;
    o = new[o.size() + 1](o);
  endtask
  task automatic grow_queue(inout int o [$]);
    foreach (o[i])
      o[i] += 1;
    o.push_back(9);
  endtask
  initial begin
    automatic int own [$] = '{1, 2};
    d = '{1, 2};
    grow_dynamic(d);
    $display("dynamic formal, dynamic actual %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    q = '{5, 6};
    grow_dynamic(q);
    $display("dynamic formal, queue actual %0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    grow_queue(own);
    $display("queue formal, queue actual %0d: %0d %0d %0d", own.size(), own[0], own[1], own[2]);
    d = '{3, 4};
    grow_queue(d);
    $display("queue formal, dynamic actual %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    $finish;
  end
endmodule
