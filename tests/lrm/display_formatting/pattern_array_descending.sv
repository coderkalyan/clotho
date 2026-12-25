// The pattern %p prints for a descending array starts at the left bound when it
// has no index labels; with labels, each label belongs to its element. All the
// legal forms print "ok", anything else is shown as it is.
module top;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  int a [2:0] = '{10, 20, 30};
  string s;
  initial begin
    s = squeeze($sformatf("%p", a));
    if (s == "'{10,20,30}" || s == "'{2:10,1:20,0:30}" || s == "'{0:30,1:20,2:10}")
      $display("ok");
    else
      $display("%s", s);
  end
endmodule
