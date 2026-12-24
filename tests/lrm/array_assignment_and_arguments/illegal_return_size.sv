module top;
  typedef int two_t [2];
  int a [3];
  two_t r;
  function automatic two_t cut(int d [3]);
    return d;
  endfunction
  initial begin
    r = cut(a);
  end
endmodule
