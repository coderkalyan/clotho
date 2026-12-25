// 35.5.6, 35.7: string is permitted as an input argument.
module t;
  import "DPI-C" function int imp_length(input string s);
  export "DPI-C" function exp_length;
  function int exp_length(input string s); return s.len(); endfunction
  initial begin
    $display("length %0d", exp_length("abc"));
    $display("empty %0d", exp_length(""));
  end
endmodule
