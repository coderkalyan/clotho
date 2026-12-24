// 11.4.3, 11.6.1: / and % use all bits of both operands, beyond 64 and beyond
// 128, and keep the signed rules there.
module test;
  // a104 = 2**35 * d104 + 7, d104 = 2**65 + 1
  logic [103:0] a104 = 104'h10_0000_0000_0000_0008_0000_0007;
  logic [103:0] d104 = 104'h2_0000_0000_0000_0001;
  // s100 = -(2**64 + 5)
  logic signed [99:0] s100 = -100'sh1_0000_0000_0000_0005, t100 = 100'sd16;
  logic [199:0] a200, d200;
  logic [255:0] a256, d256;
  initial begin
    $display("104 bits / = %0h", a104 / d104);
    $display("104 bits %% = %0h", a104 % d104);
    $display("100 bits signed / = %h", s100 / t100);
    $display("100 bits signed %% = %h", s100 % t100);
    // (2**191 + 3) / (2**189 + 1): the leading digits alone suggest 4
    a200 = '0;
    a200[191] = 1'b1;
    a200[1:0] = 2'b11;
    d200 = '0;
    d200[189] = 1'b1;
    d200[0] = 1'b1;
    $display("200 bits / = %0h", a200 / d200);
    $display("200 bits %% = %0h", a200 % d200);
    // 2**255 / (2**191 + 1): the leading words are equal
    a256 = '0;
    a256[255] = 1'b1;
    d256 = '0;
    d256[191] = 1'b1;
    d256[0] = 1'b1;
    $display("256 bits / = %0h", a256 / d256);
    $display("256 bits %% = %0h", a256 % d256);
  end
endmodule
