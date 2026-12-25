// 6.12: a shortreal is a C float: it keeps 24 significant bits.
module top;
  shortreal s;
  real      r;
  initial begin
    s = 16777215.0;
    r = s;
    $display("24 bits %.0f", r);
    s = 1.000000001;
    r = s;
    $display("rounded to 1.0 %b", r == 1.0);
    s = -1.5;
    $display("bits %h", $shortrealtobits(s));
  end
endmodule
