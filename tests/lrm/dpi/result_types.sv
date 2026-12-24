// 35.5.5, 6.22.1: permitted result types and typedefs of them, imported and exported.
module t;
  typedef int word_t;
  typedef logic flag_t;

  import "DPI-C" function void imp_void();
  import "DPI-C" function byte imp_byte();
  import "DPI-C" function shortint imp_shortint();
  import "DPI-C" function int imp_int();
  import "DPI-C" function longint imp_longint();
  import "DPI-C" function real imp_real();
  import "DPI-C" function bit imp_bit();
  import "DPI-C" function logic imp_logic();
  import "DPI-C" function word_t imp_word();
  import "DPI-C" function flag_t imp_flag();

  export "DPI-C" function exp_void;
  export "DPI-C" function exp_byte;
  export "DPI-C" function exp_shortint;
  export "DPI-C" function exp_int;
  export "DPI-C" function exp_longint;
  export "DPI-C" function exp_real;
  export "DPI-C" function exp_bit;
  export "DPI-C" function exp_logic;
  export "DPI-C" function exp_word;
  export "DPI-C" function exp_flag;

  function void exp_void(); $display("void"); endfunction
  function byte exp_byte(); return -5; endfunction
  function shortint exp_shortint(); return -300; endfunction
  function int exp_int(); return 70000; endfunction
  function longint exp_longint(); return -64'sd9000000000; endfunction
  function real exp_real(); return 2.5; endfunction
  function bit exp_bit(); return 1'b1; endfunction
  function logic exp_logic(); return 1'bx; endfunction
  function word_t exp_word(); return -42; endfunction
  function flag_t exp_flag(); return 1'bz; endfunction

  initial begin
    exp_void();
    $display("byte %0d", exp_byte());
    $display("shortint %0d", exp_shortint());
    $display("int %0d", exp_int());
    $display("longint %0d", exp_longint());
    $display("real %0.1f", exp_real());
    $display("bit %b", exp_bit());
    $display("logic %b", exp_logic());
    $display("typedef of int %0d", exp_word());
    $display("typedef of logic %b", exp_flag());
  end
endmodule
