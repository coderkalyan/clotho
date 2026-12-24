// 35.7, 13.4.3: an exported function can still be a constant function.
module t;
  export "DPI-C" function width_of;
  function int width_of(int n);
    return n * 2 + 1;
  endfunction
  localparam int W = width_of(3);
  logic [W-1:0] v;
  initial $display("W=%0d bits=%0d", W, $bits(v));
endmodule
