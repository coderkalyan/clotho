// Only the format argument is a format string. A percent sign in a later argument, even
// in a string literal, is an ordinary character.
module only_format_interpreted;
  string s, v;

  initial begin
    v = "%%";
    $sformat(s, "%s|%s|%0d", "50%d", v, 7);
    $display("[%s]", s);
    s = $sformatf("%s|%s|%0d", "50%d", v, 8);
    $display("[%s]", s);
  end
endmodule
