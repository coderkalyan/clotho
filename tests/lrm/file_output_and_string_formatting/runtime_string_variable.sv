// With a format known only at run time, %s and %0s take a string variable.
module runtime_string_variable;
  string fmt, s, text;

  initial begin
    text = "hi";
    fmt = "%s|%0s";
    $sformat(s, fmt, text, text);
    $display("[%s]", s);
  end
endmodule
