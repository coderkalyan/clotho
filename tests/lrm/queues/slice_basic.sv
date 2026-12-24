// 7.10.1: Q[a:b] is a queue of the b-a+1 elements a to b. The bounds can be any
// integral expressions, and a > b gives the empty queue.
module top;
  int q[$] = {10, 20, 30, 40, 50};
  int r[$];
  int a, b;

  function void show(string tag);
    $write("%s %0d:", tag, r.size());
    for (int i = 0; i < r.size(); i++) $write(" %0d", r[i]);
    $write("\n");
  endfunction

  initial begin
    a = 1;
    b = 3;
    r = q[a:b];
    show("a to b");
    r = q[b:a];
    show("b to a");
    r = q[b:b];
    show("b to b");
    r = q[a+1:q.size()-1];
    show("expressions");
    r = q[$-1:$];
    show("last two");
    $display("source %0d", q.size());
  end
endmodule
