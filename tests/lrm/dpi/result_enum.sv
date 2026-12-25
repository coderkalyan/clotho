// 35.5.5, H.7.3: an enumeration is a permitted result type if its base type is.
module t;
  typedef enum int {LOW = 3, HIGH = 9} level_t;
  import "DPI-C" function level_t imp_level();
  export "DPI-C" function exp_level;
  function level_t exp_level(); return HIGH; endfunction
  initial $display("level %0d", exp_level());
endmodule
