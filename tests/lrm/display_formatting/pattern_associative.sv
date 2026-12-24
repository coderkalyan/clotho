// The pattern of an associative array needs its indices, because the literal of
// such an array has no positional form. Either order of the entries prints
// "ok", anything else is shown as it is.
module top;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  int m [int];
  int n [string];
  string s;
  initial begin
    m[10] = 5;
    m[20] = 6;
    n["key"] = 7;
    s = squeeze($sformatf("%p", m));
    if (s == "'{10:5,20:6}" || s == "'{20:6,10:5}") $display("ok");
    else $display("%s", s);
    $display("%s", squeeze($sformatf("%p", n)));
  end
endmodule
