// %p prints a tagged union as tag:value for the member that is valid, which
// need not be the first. What surrounds tag:value is left open, so only the
// parts are checked, without white space.
module top;
  typedef union tagged {
    int Alpha;
    int Omega;
  } either_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  function automatic bit has(string s, string part);
    for (int i = 0; i + part.len() <= s.len(); i++)
      if (s.substr(i, i + part.len() - 1) == part) return 1;
    return 0;
  endfunction
  either_t u;
  string s;
  initial begin
    u = tagged Omega 42;
    s = squeeze($sformatf("%p", u));
    $display("valid member %0d", has(s, "Omega:42"));
    $display("other member %0d", has(s, "Alpha"));
  end
endmodule
