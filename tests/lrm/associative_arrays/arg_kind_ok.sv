// 7.9.10: legal counterpart of arg_queue_to_aa and arg_aa_to_queue.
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
    $display("%0d", count_aa(a));
    $display("%0d", count_q(q));
  end
endmodule
