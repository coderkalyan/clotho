// 7.10.5, 13.5.2: an unbounded queue passed to a bounded ref formal stays unbounded.
// The formal is the variable of the caller, which has no bound, so nothing is
// discarded and there is no warning.
module top;
  int q[$] = {1, 2, 3};

  function automatic void change(ref int f[$:1]);
    f[0] = 5;
    f.push_back(9);
  endfunction

  initial begin
    change(q);
    $write("%0d:", q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  end
endmodule
