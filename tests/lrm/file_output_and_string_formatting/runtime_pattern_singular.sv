// %p in a format known only at run time prints an int as a signed number, a real as without
// a format, and a string literal in quotes. White space is left out, as the values may be
// padded.
module runtime_pattern_singular;
  string fmt;
  int i;
  real r;

  function automatic string squeeze(string s);
    string t = "";
    for (int k = 0; k < s.len(); k++)
      if (s.substr(k, k) != " ") t = {t, s.substr(k, k)};
    return t;
  endfunction

  initial begin
    i = -3;
    r = 1.5;
    fmt = "%p|%p";
    $display("[%s]", squeeze($sformatf(fmt, i, r)));
    fmt = "%p";
    $display("[%s]", squeeze($sformatf(fmt, "qq")));
  end
endmodule
