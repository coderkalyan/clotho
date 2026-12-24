// 35.2.1, 35.4, 35.7: each block of a loop generate is a scope of its own.
module t;
  for (genvar i = 0; i < 2; i++) begin : g
    import "DPI-C" function void imp_gen(input int a);
    export "DPI-C" function which;
    function int which(); return 10 + i; endfunction
  end
  initial $display("%0d %0d", g[0].which(), g[1].which());
endmodule
