// 27.3, 6.21: a static variable of a function in a block is distinct in each block instance.
module m;
  for (genvar i = 0; i < 2; i++) begin : g
    function int count();
      static int n = 0;
      n = n + i + 1;
      return n;
    endfunction
  end
endmodule

module top;
  m a();
  m b();
  initial begin
    $display("a.g[0] %0d", a.g[0].count());
    $display("a.g[0] %0d", a.g[0].count());
    $display("a.g[1] %0d", a.g[1].count());
    $display("b.g[0] %0d", b.g[0].count());
    $display("b.g[1] %0d", b.g[1].count());
  end
endmodule
