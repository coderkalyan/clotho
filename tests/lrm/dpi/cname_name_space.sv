// 35.4: linkage names have a name space of their own and declare nothing in the scope.
module t;
  import "DPI-C" tally = function void imp_tally(input int a);
  import "DPI-C" twice = function void imp_twice(input real a);
  export "DPI-C" thrice = function triple;
  int tally = 5;
  function int twice(int a); return 2 * a; endfunction
  function int triple(int a); return 3 * a; endfunction
  function string thrice(); return "local"; endfunction
  initial $display("%0d %0d %0d %s", tally, twice(3), triple(3), thrice());
endmodule
