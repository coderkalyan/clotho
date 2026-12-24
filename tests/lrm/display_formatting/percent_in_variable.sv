// Percent sequences are interpreted only in string literal arguments. In a
// string variable they are plain characters and take no argument.
module top;
  string s = "%0d %% %m";
  initial begin
    $display(s, 4'd5);
    $display("%s|", s);
  end
endmodule
