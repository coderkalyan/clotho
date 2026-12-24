// A limit on the output of %p may not be below 1024 characters, so a string of
// 1000 characters is printed whole, and so are two of 450 in a structure.
module top;
  typedef struct {
    string a;
    string b;
  } pair_t;
  function automatic int count(string s, string part);
    int n = 0;
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) == part) n++;
    return n;
  endfunction
  string s = {1000{"w"}};
  pair_t p;
  string r;
  initial begin
    $display("string %0d", count($sformatf("%p", s), "w"));
    p.a = {450{"y"}};
    p.b = {450{"z"}};
    r = $sformatf("%p", p);
    $display("struct %0d %0d", count(r, "y"), count(r, "z"));
  end
endmodule
