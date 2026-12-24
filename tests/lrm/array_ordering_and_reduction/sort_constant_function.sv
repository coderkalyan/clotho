// 13.4.3, 7.12.2: a constant function may call sort() on its own variable.
module top;
  function automatic int middle(int a, int b, int c);
    int t[3];
    t = '{a, b, c};
    t.sort();
    return t[1];
  endfunction
  localparam int M = middle(9, 2, 5);
  logic [M-1:0] v;
  initial $display("M=%0d bits=%0d", M, $bits(v));
endmodule
