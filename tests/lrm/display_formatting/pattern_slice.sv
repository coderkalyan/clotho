// %p takes a slice of an unpacked array, whose position may change between
// calls. White space and index labels are removed before printing.
module top;
  function automatic string plain(string s);
    string r = "";
    string num = "";
    string c;
    for (int i = 0; i < s.len(); i++) begin
      c = s.substr(i, i);
      if (c == " " || c == "\n" || c == "\t") continue;
      if (c >= "0" && c <= "9") num = {num, c};
      else begin
        if (c != ":") r = {r, num, c};
        num = "";
      end
    end
    return {r, num};
  endfunction
  int a [5] = '{11, 12, 13, 14, 15};
  initial
    for (int i = 0; i < 3; i++)
      $display("from %0d %s", i, plain($sformatf("%p", a[i +: 2])));
endmodule
