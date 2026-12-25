// An untagged packed union is one singular value: %p prints it as a number and
// not by its first member. White space is removed before printing.
module top;
  typedef union packed {
    struct packed {
      bit [3:0] a;
      bit [3:0] b;
    } s;
    bit [7:0] r;
  } both_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  both_t u = 8'h12;
  initial $display("%s", squeeze($sformatf("%p", u)));
endmodule
