// 35.5.5, 35.5.6, H.7.4: the unsigned forms of the integer types are supported.
module t;
  import "DPI-C" function void imp_args(input byte unsigned a, shortint unsigned b,
                                        int unsigned c, longint unsigned d);
  import "DPI-C" function int unsigned imp_result();
  export "DPI-C" function exp_wrap;
  function int unsigned exp_wrap(byte unsigned a);
    return a - 256;
  endfunction
  initial $display("wrap=%0d", exp_wrap(8'd255));
endmodule
