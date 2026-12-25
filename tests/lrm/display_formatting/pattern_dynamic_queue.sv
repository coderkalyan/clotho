// %p prints the current elements of a dynamic array and of a queue as a
// pattern. White space and index labels are removed before printing.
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
  int    d [] = '{7, 8};
  string q [$] = '{"m", "n"};
  initial begin
    $display("%s", plain($sformatf("%p", d)));
    q.push_back("o");
    $display("%s", plain($sformatf("%p", q)));
  end
endmodule
