// 7.10.2.3: delete(i) removes one item, delete() removes all of them.
module top;
  int q[$] = {1, 2, 3, 4};

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q.delete(1);
    show("middle");
    q.delete(2);
    show("last");
    q.delete(0);
    show("first");
    q.push_back(5);
    q.delete();
    show("all");
    q.push_back(6);
    show("reused");
  end
endmodule
