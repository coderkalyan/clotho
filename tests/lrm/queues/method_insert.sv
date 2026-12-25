// 7.10.2.2: insert() puts the item at the index and moves the elements from there
// on up by one. An index equal to the size is valid and appends.
module top;
  int q[$] = {10, 30};

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q.insert(1, 20);
    show("middle");
    q.insert(0, 5);
    show("front");
    q.insert(4, 40);
    show("size");
  end
endmodule
