// 12.7.3: a function's result can be iterated once it is in a variable.
module t;
  typedef int pair_t [2];
  pair_t v;

  function automatic pair_t get();
    pair_t r;
    r[0] = 4;
    r[1] = 5;
    return r;
  endfunction

  initial begin
    v = get();
    foreach (v[i]) $display("%0d %0d", i, v[i]);
  end
endmodule
