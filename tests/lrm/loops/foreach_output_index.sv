// 12.7.3: a foreach loop variable is read-only, so no output argument can
// write it.
module t;
  int a [2];

  function void set(output int v);
    v = 5;
  endfunction

  initial
    foreach (a[i]) begin
      set(i);
      $display("%0d", i);
    end
endmodule
