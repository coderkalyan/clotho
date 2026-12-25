// %p and %0p take one argument for a whole aggregate, so the formats around
// them keep theirs. The form of %0p is left open: only what follows is printed.
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  pair_t v = '{1, 2};
  string s;
  initial begin
    $display("%s", squeeze($sformatf("x=%0d;%p;y=%0d", 7, v, 8)));
    s = $sformatf("%0p-%0d", v, 9);
    $display("short %s", s.substr(s.len() - 2, s.len() - 1));
  end
endmodule
