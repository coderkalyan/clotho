// 12.7.3: the array cannot be a function call used as an implicit variable.
module t;
  typedef int pair_t [2];

  function automatic pair_t get();
    pair_t r;
    r[0] = 4;
    r[1] = 5;
    return r;
  endfunction

  initial begin
    foreach (get()[i]) $display("%0d", i);
  end
endmodule
