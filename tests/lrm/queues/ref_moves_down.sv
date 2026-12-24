// 7.10.3: pop_front(), pop_back() and delete(i) leave the references to the
// elements that remain valid.
module top;
  int q[$] = {10, 20, 30, 40, 50};

  function automatic void change(ref int r);
    void'(q.pop_front());
    q.delete(0);
    void'(q.pop_back());
    $display("holds %0d", r);
    r = 99;
    $write("%0d:", q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial change(q[2]);
endmodule
