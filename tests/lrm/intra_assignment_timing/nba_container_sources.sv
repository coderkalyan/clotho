// 9.4.5, 10.4.2: a timed nonblocking assignment to a string or a container evaluates its source
// when the statement executes, whatever the source is, and writes it later.
module top;
  typedef struct {
    string s;
    int q [$];
    logic [3:0] n;
  } rec_t;
  logic clk = 0;
  string s, t = "old";
  int q [$], qd [$], qf [$], qc [$], r [$] = '{1, 2};
  int bounded [$:1];
  int d [], dq [], f [3] = '{7, 8, 9};
  int aa [string], ab [string];
  rec_t x, lit, pick, y;
  string names [2];
  logic which = 1;

  function automatic void show();
    $display("%s %p %p %p %p %p %p", s, q, qd, qf, qc, d, dq);
    $display("%p %p %p", bounded, aa, ab);
    $display("%p %p %p %p", x, lit, pick, names);
  endfunction

  initial begin
    y.s = "y";
    y.q = '{4};
    y.n = 4'h5;
    d = '{3};
    s <= #2 t;
    q <= #2 r;
    qd <= #2 d;
    qf <= #2 f;
    qc <= #2 {r, 3};
    d <= #2 '{5, 6};
    dq <= #2 r;
    bounded <= #2 r;
    aa <= #2 '{"a": 1, "b": 2};
    ab <= #2 aa;
    x <= #2 y;
    lit <= #2 '{"lit", '{9, 9}, 4'h1};
    pick <= #2 which ? y : lit;
    names <= #2 '{t, "two"};
    t = "new";
    r = '{100};
    f[0] = 0;
    y.s = "changed";
    y.q.push_back(99);
    which = 0;
    #1 $display("[%s] %0d %0d %0d %0d %0d %0d %0d %0d %0d", s, q.size(), qd.size(), qf.size(),
                qc.size(), dq.size(), bounded.size(), aa.num(), ab.num(), x.q.size());
    #2 show();
    q <= repeat (2) @(posedge clk) r;
    s <= @(posedge clk) t;
    r = '{200};
    t = "newer";
    #1 clk = 1;
    #1 $display("%s %p", s, q);
    clk = 0;
    #1 clk = 1;
    #1 $display("%s %p", s, q);
  end
endmodule
