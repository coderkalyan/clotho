// 7.10.2.4 to 7.10.2.7: push_front and pop_front work at element 0, push_back and
// pop_back at element $; each pop returns the element it removes.
module top;
  int q[$];
  int v;

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q.push_back(3);
    q.push_back(4);
    q.push_front(2);
    q.push_front(1);
    show("pushed");
    v = q.pop_front();
    $display("front %0d", v);
    v = q.pop_back();
    $display("back %0d", v);
    show("popped");
  end
endmodule
