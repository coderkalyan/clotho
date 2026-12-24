// 7.10.2.3: delete() with an index that is negative, not below the size or partly
// unknown has no effect. An unknown index is not a missing one.
module top;
  int q[$] = {1, 2};

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q.delete(-1);
    show("negative");
    q.delete(2);
    show("size");
    q.delete('x);
    show("x");
    q.delete(2'b0z);
    show("one z bit");
  end
endmodule
