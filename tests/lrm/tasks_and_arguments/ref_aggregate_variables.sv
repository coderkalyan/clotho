module top;
  typedef struct {
    int n;
    string s;
  } record_t;
  string t = "a";
  record_t v;
  int q[$];
  task automatic change(ref string x, ref record_t y, ref int z[$]);
    #1 x = {x, "b"};
    #1 y.n = 3;
    #1 z.push_back(7);
    #1 y = '{8, "z"};
    #5;
  endtask
  initial change(t, v, q);
  initial @(t) $display("string %s at %0d", t, $time);
  initial @(v.n) $display("member %0d at %0d", v.n, $time);
  initial @(q.size()) $display("queue size %0d at %0d", q.size(), $time);
  initial #3 @(v.n) $display("member %0d at %0d", v.n, $time);
endmodule
