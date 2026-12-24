// 7.9.10: another kind of array cannot be passed to an associative array argument.
module top;
  int a[int], q[$];
  function automatic int count_aa(int x[int]);
    return x.num();
  endfunction
  function automatic int count_q(int x[$]);
    return x.size();
  endfunction
  initial begin
    a[4] = 40;
    q = {1, 2};
    $display("%0d", count_aa(q));
    $display("%0d", count_q(q));
  end
endmodule
