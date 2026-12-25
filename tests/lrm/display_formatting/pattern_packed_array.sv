// A packed array is a singular value: %p prints it as one number, not as a
// pattern of its elements. White space is removed before printing.
module top;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  logic [1:0][3:0] v = 8'h2a;
  initial $display("%s", squeeze($sformatf("%p", v)));
endmodule
