// %p prints an unpacked array as a pattern, nested for each dimension. An
// array of byte is no exception, although %s prints it as text. White space
// and index labels are left open, so both are removed before printing.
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
  int  a [2][3] = '{'{1, 2, 3}, '{4, 5, 6}};
  byte b [2] = '{97, 98};
  initial begin
    $display("%s", plain($sformatf("%p", a)));
    $display("%s", plain($sformatf("%p", b)));
  end
endmodule
