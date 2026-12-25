// %p prints a tagged union whose valid member is void as its tag alone. White
// space is removed before printing.
module top;
  typedef union tagged {
    void Invalid;
    int  Valid;
  } maybe_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  maybe_t u;
  initial begin
    u = tagged Invalid;
    $display("%s", squeeze($sformatf("%p", u)));
  end
endmodule
