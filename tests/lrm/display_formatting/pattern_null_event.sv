// %p prints a null event as null, alone, as a member and as an element. White
// space is removed, and either form of the queue prints "ok".
module top;
  typedef struct {
    event h;
    int   n;
  } holder_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  event h = null;
  holder_t v;
  event q [$];
  string s;
  initial begin
    v.h = null;
    v.n = 3;
    q.push_back(null);
    $display("alone %p", h);
    $display("member %s", squeeze($sformatf("%p", v)));
    s = squeeze($sformatf("%p", q));
    if (s == "'{null}" || s == "'{0:null}") $display("element ok");
    else $display("element %s", s);
  end
endmodule
