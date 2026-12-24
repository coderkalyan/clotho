// 7.10.4: the assignments listed there give the same queue as the method named
// beside each of them. The source is built from the queue as it was before the
// assignment, however often the queue appears in it.
module top;
  int q[$] = {2, 4, 8};
  int e, pos;

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q = {q, 6};
    show("push_back");
    e = 1;
    q = {e, q};
    show("push_front");
    q = q[1:$];
    show("pop_front");
    q = q[0:$-1];
    show("pop_back");
    e = 3;
    pos = 1;
    q = {q[0:pos-1], e, q[pos:$]};
    show("insert at pos");
    e = 5;
    pos = 2;
    q = {q[0:pos], e, q[pos+1:$]};
    show("insert after pos");
    q = q[2:$];
    show("drop two");
    q = q[1:$-1];
    show("drop ends");
    q = {};
    show("delete");
    q = {1, 2, 3};
    q = {q[1:$], q, q[0]};
    show("three times itself");
  end
endmodule
