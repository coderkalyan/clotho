// %p prints an integral element as it would print without a format: Z if some bits are z
// and none is x, X if some bits are x. White space is removed. Index labels are left
// open: either form prints "ok", anything else is shown as it is.
module top;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  logic [7:0] q [$];
  string s;
  initial begin
    q.push_back(8'bzzzz0101);
    q.push_back(8'b0000xxxx);
    s = squeeze($sformatf("%p", q));
    if (s == "'{Z,X}" || s == "'{0:Z,1:X}") $display("ok");
    else $display("%s", s);
  end
endmodule
