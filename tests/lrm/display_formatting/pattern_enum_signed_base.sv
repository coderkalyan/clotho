// A value that no name of the enumeration has prints according to the base type, here a
// signed one. White space is removed before printing.
module top;
  typedef enum byte {LOW = 1} level_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  level_t e;
  initial begin
    e = level_t'(8'hF7);
    $display("%s", squeeze($sformatf("%p", e)));
  end
endmodule
