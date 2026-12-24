// 23.4: a nested module can use any name of the module around it, including types and
// functions, unless a local name hides it.
module top;
  typedef logic [3:0] nibble_t;
  logic [7:0] v = 8'h11, w = 8'h22;
  function logic [7:0] twice(input logic [7:0] x);
    return x + x;
  endfunction
  module inner;
    logic [7:0] w = 8'h33;
    nibble_t n = '1;
    initial begin
      #1 $display("variables: v=%h w=%h", v, w);
      $display("type: %b", n);
      $display("function: %h", twice(8'h21));
      v = 8'h44;
    end
  endmodule
  inner i();
  initial #2 $display("in top: v=%h w=%h", v, w);
endmodule
