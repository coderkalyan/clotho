// 35.5.5: string is a permitted result type.
module t;
  import "DPI-C" function string imp_string();
  export "DPI-C" function exp_string;
  function string exp_string(); return "text"; endfunction
  initial $display("string %s", exp_string());
endmodule
