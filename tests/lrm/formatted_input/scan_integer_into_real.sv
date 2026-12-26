// 21.3.4.3 with 6.12.1: an integer conversion into a real or shortreal stores the
// value of the number; %c stores the 8-bit ASCII value of the character.
module scan_integer_into_real;
  real d, h, o, b, n, c;
  shortreal s;
  integer code;
  initial begin
    code = $sscanf("12 12 12 101 -12 A 12", "%d %h %o %b %d %c %d",
                   d, h, o, b, n, c, s);
    $display("%0d", code);
    $display("d %f", d);
    $display("h %f", h);
    $display("o %f", o);
    $display("b %f", b);
    $display("negative d %f", n);
    $display("c %f", c);
    $display("d into shortreal %f", s);
  end
endmodule
