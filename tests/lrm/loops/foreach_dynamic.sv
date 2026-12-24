// 12.7.3: a dynamic array is iterated over the size it has when the loop runs.
module t;
  int d [];

  function void visit();
    foreach (d[i]) $display("%0d of %0d", i, d.size());
  endfunction

  initial begin
    d = new[1];
    visit();
    d = new[3];
    visit();
  end
endmodule
