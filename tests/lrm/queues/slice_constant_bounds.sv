// 7.10.1: constant bounds follow the same rules as variable ones. Reversed or
// outside the queue, they are legal and select what exists.
module top;
  int q[$] = {10, 20, 30, 40, 50};
  int r[$];

  function void show(string tag);
    $write("%s %0d:", tag, r.size());
    for (int i = 0; i < r.size(); i++) $write(" %0d", r[i]);
    $write("\n");
  endfunction

  initial begin
    r = q[3:1];
    show("reversed");
    r = q[-1:1];
    show("negative");
    r = q[3:9];
    show("beyond");
  end
endmodule
