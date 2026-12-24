// %p prints only the first declared member of an unpacked union. The form
// around the value is left open, so its parts are counted. Both members hold
// the same bits, so a second member would repeat the value.
module top;
  typedef union {
    int alpha;
    int omega;
  } both_t;
  function automatic int count(string s, string part);
    int n = 0;
    for (int i = 0; i + part.len() <= s.len(); i++)
      if (s.substr(i, i + part.len() - 1) == part) n++;
    return n;
  endfunction
  both_t u;
  string s;
  initial begin
    u.alpha = 1234567;
    s = $sformatf("%p", u);
    $display("values %0d", count(s, "1234567"));
    $display("second member %0d", count(s, "omega"));
  end
endmodule
