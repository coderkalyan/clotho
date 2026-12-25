// 35.5.6: enumeration types are permitted as formal arguments.
module t;
  typedef enum {RED, GREEN, BLUE} color_t;
  typedef enum logic [1:0] {IDLE, BUSY, DONE} state_t;
  import "DPI-C" function void imp_enums(input color_t c, output state_t s);
  export "DPI-C" function exp_enums;
  function void exp_enums(input color_t c, output state_t s);
    if (c == BLUE) s = DONE;
    else s = IDLE;
  endfunction
  state_t s;
  initial begin
    exp_enums(BLUE, s);
    $display("s=%0d", s);
  end
endmodule
