// 7.10.4, 7.10.1: the same assignments at the ends of the queue, where a slice in
// them is empty, and on queues too short for them.
module top;
  int q[$];
  int pos;

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q = {2, 4};
    pos = 0;
    q = {q[0:pos-1], 9, q[pos:$]};
    show("insert at 0");
    q = {2, 4};
    pos = 2;
    q = {q[0:pos-1], 9, q[pos:$]};
    show("insert at size");
    q = {7};
    q = q[1:$];
    show("one without first");
    q = {7};
    q = q[0:$-1];
    show("one without last");
    q = {7};
    q = q[1:$-1];
    show("one without ends");
    q = {};
    q = q[1:$];
    show("empty without first");
  end
endmodule
