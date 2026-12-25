// 7.10.3: push_front() and insert() leave a reference to an existing element valid;
// it follows the element to its new index.
module top;
  int q[$] = {10, 20, 30};

  function automatic void change(ref int r);
    q.push_front(5);
    q.insert(2, 15);
    $display("holds %0d", r);
    r = 99;
    $write("%0d:", q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial change(q[1]);
endmodule
