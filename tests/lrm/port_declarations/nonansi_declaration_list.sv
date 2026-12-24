// In one port declaration the packed range is shared and each name has its own
// unpacked dimensions.
module m(a, b);
  input wire [3:0] a [0:1], b;
  initial begin
    #1;
    $display("a %0d bits, b %0d bits", $bits(a), $bits(b));
    $display("%h %h %h", a[0], a[1], b);
  end
endmodule

module top;
  logic [3:0] src [0:1];
  initial begin
    src[0] = 4'h1;
    src[1] = 4'h2;
  end
  m u(src, 4'h3);
endmodule
