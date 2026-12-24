// 13.4: formals may be declared in the body, mixed with other declarations, and
// are bound in the order of their declarations.
module top;
  function logic [15:0] f;
    input [7:0] x;
    int scale;
    input [7:0] y;
    scale = 2;
    return (x - y) * scale;
  endfunction

  initial $display("%0d", f(8'd9, 8'd4));
endmodule
