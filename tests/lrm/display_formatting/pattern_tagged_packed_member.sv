// %p prints the valid member of a packed tagged union with the member's own width and
// sign, also when the union is wider. What surrounds tag:value is left open, so only that
// part is checked, without white space.
module top;
  typedef union tagged packed {
    byte b;
    int  w;
  } mix_t;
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
  mix_t u;
  initial begin
    u = tagged b (8'hAB);
    $display("byte member %0d", has(squeeze($sformatf("%p", u)), "b:-85"));
    u = tagged w (32'hDEADBEEF);
    $display("int member %0d", has(squeeze($sformatf("%p", u)), "w:-559038737"));
  end
endmodule
