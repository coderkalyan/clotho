// %%p is a percent sign and the letter p: it takes no argument, so the two %p after it get
// theirs. White space is removed before printing.
module top;
  typedef struct {
    int x;
  } single_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  single_t a = '{1};
  single_t b = '{2};
  initial $display("%s", squeeze($sformatf("%%p [%p] and [%p] 100%%", a, b)));
endmodule
