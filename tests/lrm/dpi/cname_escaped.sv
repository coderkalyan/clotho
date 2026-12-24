// 35.4: escaped identifiers as linkage names and as SystemVerilog names.
module t;
  import "DPI-C" init_1 = function void \init[1] ();
  import "DPI-C" \begin = function void \init[2] ();
  import "DPI-C" function void \module ();
  export "DPI-C" f_plus = function \f+ ;
  export "DPI-C" \initial = function plain;
  function int \f+ (int a); return a + 1; endfunction
  function int plain(int a); return a + 2; endfunction
  initial $display("%0d %0d", \f+ (1), plain(1));
endmodule
