// In the loop over its own array, size() is state. A size that appears nowhere
// else is not constrained, so the queue keeps the size that the program gave it.
module top;
  class C;
    rand bit [7:0] q[$];
    constraint c { foreach (q[i]) q[i] == q.size() - i; }
  endclass

  C c;
  int ok;

  task call;
    ok = c.randomize();
    $write("ok=%0d size=%0d:", ok, c.q.size());
    for (int i = 0; i < c.q.size(); i++) $write(" %0d", c.q[i]);
    $write("\n");
  endtask

  initial begin
    c = new;
    c.q = {9, 9, 9};
    call;
    c.q.push_back(9);
    c.q.push_back(9);
    call;
  end
endmodule
