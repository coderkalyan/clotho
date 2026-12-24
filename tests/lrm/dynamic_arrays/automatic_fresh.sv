// 7.5, 6.21: an automatic dynamic array is uninitialized, so empty, on every call.
module test;
  function automatic int before_new(int n);
    int d[];
    before_new = d.size();
    d = new[n];
    d[0] = n;
  endfunction
  initial begin
    $display("%0d", before_new(3));
    $display("%0d", before_new(5));
  end
endmodule
