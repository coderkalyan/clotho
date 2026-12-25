// %p goes down through every mix of aggregates to the singular elements. White
// space is removed. Index labels of fixed arrays and queues are left open:
// either form prints "ok", anything else is shown as it is.
module top;
  typedef enum {ON, OFF} switch_t;
  typedef struct {
    switch_t sw;
    string   s;
  } pair_t;
  typedef struct {
    int n;
  } single_t;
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
  pair_t   va [int];
  single_t a [2] = '{'{1}, '{2}};
  holder_t h;
  string   s;
  initial begin
    va[10] = '{OFF, "switch10"};
    h.q = '{4, 5};
    h.n = 6;
    $display("associative of struct %s", squeeze($sformatf("%p", va)));
    s = squeeze($sformatf("%p", a));
    if (s == "'{'{n:1},'{n:2}}" || s == "'{0:'{n:1},1:'{n:2}}") $display("array of struct ok");
    else $display("array of struct %s", s);
    s = squeeze($sformatf("%p", h));
    if (s == "'{q:'{4,5},n:6}" || s == "'{q:'{0:4,1:5},n:6}") $display("queue in struct ok");
    else $display("queue in struct %s", s);
  end
endmodule
