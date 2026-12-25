// Table 21-7: x, X, z, Z and ? are digits of %b, %o and %h; each stands for 1, 3
// or 4 bits (5.7.1), and ? is z.
module top;
  integer code;
  logic [7:0] b;
  logic [14:0] o;
  logic [19:0] h;
  initial begin
    code = $sscanf("1xX0zZ?1", "%b", b); $display("%0d %b", code, b);
    code = $sscanf("7xXz?", "%o", o);    $display("%0d %b", code, o);
    code = $sscanf("axZ?5", "%h", h);    $display("%0d %b", code, h);
  end
endmodule
