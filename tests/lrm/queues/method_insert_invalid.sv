// 7.10.2.2: insert() with an index that is negative, above the size or partly
// unknown has no effect on the queue.
module top;
  int q[$] = {1, 2};

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q.insert(-1, 9);
    show("negative");
    q.insert(3, 9);
    show("above size");
    q.insert('x, 9);
    show("x");
    q.insert(2'b0z, 9);
    show("one z bit");
  end
endmodule
