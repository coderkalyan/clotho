// %p prints an array without elements as {}, alone and as a member. White space
// is removed before printing.
module top;
  typedef struct {
    int q [$];
    int n;
  } holder_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  int q [$];
  int d [];
  int m [string];
  holder_t h;
  initial begin
    h.n = 1;
    $display("queue %s", squeeze($sformatf("%p", q)));
    $display("dynamic %s", squeeze($sformatf("%p", d)));
    $display("associative %s", squeeze($sformatf("%p", m)));
    $display("member %s", squeeze($sformatf("%p", h)));
  end
endmodule
