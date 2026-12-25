// 7.2, 7.2.2: an unpacked structure can contain dynamic arrays, queues and
// associative arrays; copying it copies their elements.
module t;
  typedef struct {
    int d[];
    int q[$];
    int m[string];
  } st;
  st x, y;

  initial begin
    x.d = new[2];
    x.d[0] = 1;
    x.d[1] = 2;
    x.q.push_back(3);
    x.m["k"] = 4;
    y = x;
    y.d[0] = 10;
    y.q.push_back(30);
    y.m["k"] = 40;
    $display("%0d %0d %0d", x.d.size(), x.q.size(), x.m.num());
    $display("%0d %0d %0d %0d", x.d[0], x.d[1], x.q[0], x.m["k"]);
    $display("%0d %0d %0d", y.d.size(), y.q.size(), y.m.num());
    $display("%0d %0d %0d %0d %0d", y.d[0], y.d[1], y.q[0], y.q[1], y.m["k"]);
  end
endmodule
