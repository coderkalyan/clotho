// 7.10.3, 7.10.4: assigning to the whole queue outdates every reference to its
// elements, even where the method with the same result would not.
module top;
  int q[$] = {10, 20, 30};

  function automatic void change(ref int r);
    q = {q, 6};
    $write("holds %0d", r);
    r = 99;
    $write(" then %0d, queue %0d:", r, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial change(q[1]);
endmodule
