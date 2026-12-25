// 7.10.5: only the elements present after the operation count against the bound.
// A full queue that loses an element before it gains one never exceeds it.
module top;
  int q[$:2] = {1, 2, 3};

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q.push_back(q.pop_front());
    show("rotate");
    q = {q[1:$], 9};
    show("shift");
  end
endmodule
