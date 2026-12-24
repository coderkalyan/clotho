// %p prints an associative array inside a structure with its indices, and goes down into
// the queues that are the elements of another. White space is removed. Index labels of a
// queue are left open: either form prints "ok", anything else is shown as it is.
module top;
  typedef struct {
    int n;
    int m [int];
  } holder_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  holder_t h;
  int      q [int][$];
  string   s;
  initial begin
    h.n = 4;
    h.m[9] = 90;
    $display("member %s", squeeze($sformatf("%p", h)));
    q[5].push_back(1);
    q[5].push_back(2);
    s = squeeze($sformatf("%p", q));
    if (s == "'{5:'{1,2}}" || s == "'{5:'{0:1,1:2}}") $display("queue element ok");
    else $display("queue element %s", s);
  end
endmodule
