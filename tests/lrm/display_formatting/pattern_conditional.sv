// %p takes a conditional expression of aggregate type, and only the operand
// that is chosen is evaluated. White space is removed before printing.
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;
  int nt = 0;
  int nf = 0;
  function automatic pair_t ft();
    nt++;
    return '{1, 10};
  endfunction
  function automatic pair_t ff();
    nf++;
    return '{2, 20};
  endfunction
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  bit c;
  string s;
  initial begin
    c = 1;
    s = squeeze($sformatf("%p", c ? ft() : ff()));
    $display("true %s calls %0d %0d", s, nt, nf);
    c = 0;
    s = squeeze($sformatf("%p", c ? ft() : ff()));
    $display("false %s calls %0d %0d", s, nt, nf);
  end
endmodule
