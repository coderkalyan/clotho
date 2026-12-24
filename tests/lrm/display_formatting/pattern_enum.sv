// %p prints the name of a valid enumeration value, and otherwise the value in
// the base type. White space is removed before printing.
module top;
  typedef enum logic [3:0] {IDLE = 4'd1, BUSY = 4'd2} state_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  state_t e;
  initial begin
    e = BUSY;
    $display("valid %s", squeeze($sformatf("%p", e)));
    e = state_t'(4'd7);
    $display("invalid %s", squeeze($sformatf("%p", e)));
  end
endmodule
