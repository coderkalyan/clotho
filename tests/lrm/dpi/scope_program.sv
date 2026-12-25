// 35.2.1, 35.7: imports and exports in a program.
program t;
  import "DPI-C" function void imp_prog(input int a);
  export "DPI-C" function exp_prog;
  function int exp_prog(int a); return a + 8; endfunction
  initial $display("%0d", exp_prog(1));
endprogram
