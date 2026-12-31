// A random index into a state queue is limited to the elements the queue has at the time of the
// call (18.3, 7.10.1, ruling). The index one past the end can be written but not read, so it is
// excluded too.
module t;
  class C;
    rand bit [2:0] y;
    bit [3:0] q[$] = '{5, 1};
    constraint c { q[y] != 1; }
  endclass

  C c;
  bit failed;

  function automatic void show(string name);
    bit seen[8];
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.y] = 1;
    end
    $write("%s:", name);
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  endfunction

  initial begin
    c = new;
    show("5 1");
    c.q.push_back(6);
    c.q.push_back(7);
    show("5 1 6 7");
    void'(c.q.pop_front());
    show("1 6 7");
    $display("failed: %0d", failed);
  end
endmodule
