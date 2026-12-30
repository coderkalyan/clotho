// 10.4.2: a nonblocking assignment takes any source a blocking one does for a queue, a dynamic
// array or an associative array, and for an aggregate that holds them. The source is evaluated in
// the active region and the target is written in the NBA region.
module top;
  typedef struct {
    string s;
    int q [$];
    int d [];
    int aa [string];
  } rec_t;
  int q [$], r [$] = '{1, 2};
  int d [], e [] = '{11, 12};
  int f [3] = '{7, 8, 9};
  int bounded [$:3];
  int aa [string];
  int qa [2][$];
  rec_t x, y, z;
  string sa [2], sb [2];
  logic which = 1'bx;
  int i = 5;

  function automatic void show();
    $display("%p %p %p %p %p", q, d, bounded, aa, aa["absent"]);
    $display("%p %p %p", x, qa, sa);
  endfunction

  initial begin
    q <= '{1, 2};
    d <= f;
    bounded <= f;
    aa <= '{"a": 1, default: -1};
    x <= '{s: "x", q: '{1}, d: '{2}, aa: '{"k": 3}};
    qa <= '{r, e};
    sa <= '{"a", "b"};
    #1 show();
    q <= e;
    d <= q;
    bounded <= {r, 3};
    qa <= '{'{5}, '{6, 7}};
    qa[i] <= r;
    y = '{s: "y", q: '{4}, d: '{5}, aa: '{"m": 6}};
    x <= y;
    y.q.push_back(0);
    y.d[0] = 0;
    y.aa["n"] = 0;
    #1 show();
    d <= bounded;
    q <= f;
    sa <= '{2{"c"}};
    qa[1] <= e;
    #1 show();
    // 11.4.11: the arms differ and the condition is unknown.
    y = '{s: "y", q: '{4}, d: '{5}, aa: '{"m": 6}};
    z = '{s: "z", q: '{8}, d: '{9}, aa: '{"m": 7}};
    x <= which ? y : z;
    sb = '{"c", "d"};
    sa <= which ? sa : sb;
    #1 $display("%0d %0d %0d %0d %p", x.s.len(), x.q.size(), x.d.size(), x.aa.num(), sa);
  end
endmodule
