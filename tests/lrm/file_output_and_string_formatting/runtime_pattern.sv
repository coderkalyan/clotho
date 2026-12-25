// %p in a format known only at run time still depends on the type of the argument: a
// string prints in quotes.
module runtime_pattern;
  string fmt, s, text;

  initial begin
    text = "hi";
    fmt = "%p";
    $sformat(s, fmt, text);
    $display("[%s]", s);
  end
endmodule
