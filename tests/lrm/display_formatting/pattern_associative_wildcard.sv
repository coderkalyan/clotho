// %p prints an associative array with a wildcard index type with its index too. White
// space is removed before printing.
module top;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  int w [*];
  initial begin
    w[7] = 70;
    $display("%s", squeeze($sformatf("%p", w)));
  end
endmodule
