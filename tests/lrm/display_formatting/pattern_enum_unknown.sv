// An enumeration value with x bits is valid when a name has exactly that value;
// otherwise %p prints it in the base type. White space is removed.
module top;
  typedef enum logic [3:0] {IDLE = 4'd1, UNK = 4'bx} state_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  state_t e;
  initial begin
    e = UNK;
    $display("valid %s", squeeze($sformatf("%p", e)));
    e = state_t'(4'b00x1);
    $display("invalid %s", squeeze($sformatf("%p", e)));
  end
endmodule
