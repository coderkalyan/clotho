// A loop variable is state in the constraint (18.5.7.1), so it can be in a bound of a queue
// slice. For i == 0 the slice q[0:-1] is empty (7.10.1) and its sum is 0. Each element is then
// one more than the sum of all before it, up to the size that the call chooses.
module t;
  class C;
    rand bit [7:0] q[$];
    constraint size { q.size() == 5; }
    constraint c { foreach (q[i]) q[i] == q[0:i-1].sum() + 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $write("returned %0d:", ret);
    foreach (c.q[i]) $write(" %0d", c.q[i]);
    $write("\n");
  end
endmodule
