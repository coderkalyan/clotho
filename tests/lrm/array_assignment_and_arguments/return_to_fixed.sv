module top;
  typedef int three_t [3:1];
  int d [];
  int g [0:2];
  function automatic three_t to_fixed(int v []);
    return v;
  endfunction
  initial begin
    d = '{4, 5, 6};
    g = to_fixed(d);
    $display("%0d %0d %0d", g[0], g[1], g[2]);
    $finish;
  end
endmodule
