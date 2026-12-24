// 7.12.2, 7.10: a queue built from both ends is ordered by position, not by storage.
module top;
  int q[$];
  function automatic void show(string label);
    $write("%s:", label);
    foreach (q[i]) $write(" %0d", q[i]);
    $display;
  endfunction
  initial begin
    q.push_back(2);
    q.push_front(7);
    q.push_back(1);
    q.push_front(9);
    q.reverse();
    show("reverse");
    q.rsort();
    show("rsort");
    q.sort();
    show("sort");
  end
endmodule
