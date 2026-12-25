// %p prints an unpacked structure as a pattern with named elements, at every
// level. An integral member prints as it would without a format, in decimal.
// White space is left open, so it is removed before printing.
module top;
  typedef struct {
    int         a;
    logic [7:0] b;
  } inner_t;
  typedef struct {
    inner_t     i;
    logic [3:0] u;
    int         n;
  } outer_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  outer_t v = '{'{1, 8'h2a}, 4'bx, -5};
  initial $display("%s", squeeze($sformatf("%p", v)));
endmodule
