// 35.5.5, 35.7, 13.4: an exported function may have an implicit result type, scalar logic.
module t;
  export "DPI-C" function invert;
  function invert(input logic a);
    return ~a;
  endfunction
  initial $display("invert %b %b", invert(1'b0), invert(1'bx));
endmodule
