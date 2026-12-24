// A type reference stands for a type in net, type parameter and function declarations.
module top;
  logic signed [7:0] a = -8'sd3;
  wire type(a) w;
  localparam type word_t = type(bit [12:0]);
  word_t x;
  int r;
  assign w = a;
  function automatic type(a) twice(type(a) v);
    return v + v;
  endfunction
  initial begin
    #1;
    r = w;
    $display("net %0d", r);
    $display("parameter %0d", $bits(x));
    r = twice(a);
    $display("function %0d", r);
  end
endmodule
