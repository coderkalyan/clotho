// 35.5.6: a packed union is permitted as a formal argument.
module t;
  typedef union packed {logic [7:0] whole; logic [1:0][3:0] halves;} view_t;
  import "DPI-C" function void imp_view(input view_t v);
  export "DPI-C" function exp_high;
  function int exp_high(input view_t v);
    return v.halves[1];
  endfunction
  view_t v;
  initial begin
    v.whole = 8'h93;
    $display("high=%0d", exp_high(v));
  end
endmodule
