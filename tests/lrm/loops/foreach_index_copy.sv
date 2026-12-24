// 12.7.3: the read-only loop variable can be copied, and the copy written.
module t;
  int a [2];
  int copy;

  function void set(output int v);
    v = 5;
  endfunction

  initial
    foreach (a[i]) begin
      copy = i;
      copy++;
      $display("%0d", copy);
      set(copy);
      $display("%0d", copy);
    end
endmodule
