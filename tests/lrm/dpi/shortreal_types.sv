// 35.5.5, 35.5.6: shortreal is permitted as a result and as an argument.
module t;
  import "DPI-C" function shortreal imp_half(input shortreal a, output shortreal b);
  export "DPI-C" function exp_half;
  function shortreal exp_half(input shortreal a, output shortreal b);
    b = a * 2.0;
    return a / 2.0;
  endfunction
  shortreal r, b;
  initial begin
    r = exp_half(0.5, b);
    $display("r=%0.2f b=%0.2f", r, b);
  end
endmodule
