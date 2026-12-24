module top;
  logic a, b, v;
  function automatic logic f(input logic x, output logic y);
    y = x;
    return x;
  endfunction
  initial begin
    force v = f(a, b);
  end
endmodule
