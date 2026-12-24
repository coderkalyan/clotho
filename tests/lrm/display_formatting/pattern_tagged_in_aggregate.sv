// A tagged union inside a structure, an array or a queue prints as tag:value for its own
// valid member, and as the tag alone if that is void. The members beside it keep their own
// rules. What surrounds tag:value is left open, so only the parts are checked, without
// white space.
module top;
  typedef union tagged packed {
    void Invalid;
    int  Valid;
  } opt_t;
  typedef union tagged {
    int i;
    int j;
  } either_t;
  typedef enum {RED, GREEN} color_t;
  typedef struct packed {
    byte hi;
    byte lo;
  } pair_t;
  typedef struct {
    opt_t   o;
    color_t c;
    pair_t  p;
  } outer_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  function automatic bit has(string s, string part);
    for (int i = 0; i + part.len() <= s.len(); i++)
      if (s.substr(i, i + part.len() - 1) == part) return 1;
    return 0;
  endfunction
  outer_t  x;
  opt_t    a [2];
  opt_t    q [$];
  either_t u [$];
  string   s;
  initial begin
    x.o = tagged Valid (7);
    x.c = GREEN;
    x.p = '{8'h11, 8'h22};
    s = squeeze($sformatf("%p", x));
    $display("structure %0d %0d %0d", has(s, "Valid:7"), has(s, "c:GREEN"),
             has(s, "p:'{hi:17,lo:34}"));
    a[0] = tagged Valid (1);
    a[1] = tagged Invalid;
    s = squeeze($sformatf("%p", a));
    $display("array %0d %0d", has(s, "Valid:1"), has(s, "Invalid"));
    q.push_back(tagged Valid (2));
    q.push_back(tagged Invalid);
    s = squeeze($sformatf("%p", q));
    $display("queue %0d %0d", has(s, "Valid:2"), has(s, "Invalid"));
    u.push_back(tagged j (7));
    s = squeeze($sformatf("%p", u));
    $display("unpacked union in queue %0d, other member %0d", has(s, "j:7"), has(s, "i:"));
  end
endmodule
