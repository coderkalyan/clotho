// A real inside %p prints as it does without a format specification, as with
// %g. White space is removed before printing.
module top;
  typedef struct {
    real r;
    int  n;
  } mix_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  mix_t v = '{1.5, 2};
  initial $display("%s", squeeze($sformatf("%p", v)));
endmodule
