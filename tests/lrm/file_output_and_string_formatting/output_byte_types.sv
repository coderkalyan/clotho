// byte can be declared unsigned, and bit [7:0] matches that type, so arrays of either
// can receive the string.
module output_byte_types;
  byte unsigned u [0:1];
  bit [7:0] b [0:1];

  initial begin
    $swrite(u, "%0d", 12);
    $swrite(b, "%0d", 34);
    $display("byte unsigned %h %h", u[0], u[1]);
    $display("bit [7:0] %h %h", b[0], b[1]);
  end
endmodule
