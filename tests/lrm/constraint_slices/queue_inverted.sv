// In a unique group, q[2:1] is empty (7.10.1), so {q[2:1], q[1:2]} has only the members q[1] and
// q[2] (18.5.4), or q[1] alone in a queue of two. The empty slice neither repeats these members
// nor removes them from the group. No variable is random, so randomize() only checks (18.11.1).
module t;
  typedef bit [2:0] queue_t[$];

  class Constant;
    queue_t q;
    constraint c { unique {q[2:1], q[1:2]}; }
  endclass

  class Variable;
    queue_t q;
    int lo = 1, hi = 2;
    constraint c { unique {q[hi:lo], q[lo:hi]}; }
  endclass

  Constant k;
  Variable v;

  task automatic show(queue_t q);
    int from_k, from_v;
    k.q = q;
    v.q = q;
    from_k = k.randomize();
    from_v = v.randomize();
    foreach (q[i]) $write("%0d ", q[i]);
    $display("returned %0d with constant bounds, %0d with variable bounds", from_k, from_v);
  endtask

  initial begin
    k = new;
    v = new;
    show({1, 5, 6, 3});
    show({0, 5, 5, 3});
    show({1, 5});
  end
endmodule
