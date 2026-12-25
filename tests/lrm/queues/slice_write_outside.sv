// 7.10.1, 7.6: a queue slice as a target is cut to the queue first. The source has
// as many elements as are left, and the write does not make the queue grow.
module top;
  int q[$];
  int p[$] = {7, 8};

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q = {1, 2, 3, 4};
    q[2:9] = p;
    show("above");
    q = {1, 2, 3, 4};
    q[-1:1] = p;
    show("below");
  end
endmodule
