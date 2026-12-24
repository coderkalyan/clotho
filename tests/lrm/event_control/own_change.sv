// 9.4.2 with 4.9.3 and 4.9.4: a process does not see its own blocking assignment
// at its next event control, because it was not waiting when it made it. It does
// see its own nonblocking assignment, which takes effect while it waits.
module own;
  int w = 0, runs = 0;
  logic [1:0] v = 2'b00;

  always @(w) if (w < 3) w = w + 1;

  always @(v[0]) if (runs < 3) begin
    v[0] = !v[0];
    runs = runs + 1;
  end
endmodule

module top;
  own u1();
  own u2();

  int n = 0, f = 0, x = 0, woke = 0;
  int m [2] = '{0, 0};
  int aa [string] = '{"k": 0};
  struct {
    int a;
    int b;
  } s = '{0, 0};
  int q [$];

  function void bump();
    if (f < 3) f = f + 1;
  endfunction

  always @(n) if (n < 3) n <= n + 1;
  always @(m[1]) if (m[1] < 3) m[1] = m[1] + 1;
  always @(aa["k"]) if (aa["k"] < 3) aa["k"] = aa["k"] + 1;
  always @(s.b) if (s.b < 3) s.b = s.b + 1;
  always @(q.size()) if (q.size() < 3) q.push_back(0);
  always @(f) bump();

  initial begin
    #1 x = 1;
    @(x) woke = $time;
  end

  initial begin
    #1 u1.w = 1;
    u1.v[0] = 1;
    n = 1;
    m[1] = 1;
    aa["k"] = 1;
    s.b = 1;
    q.push_back(0);
    f = 1;
    #2 x = 2;  // t=3
    #1 $display("blocking: %0d", u1.w);
    $display("other instance: %0d", u2.w);
    $display("runs for a bit-select: %0d", u1.runs);
    $display("runs for a bit-select, other instance: %0d", u2.runs);
    $display("nonblocking: %0d", n);
    $display("array element: %0d", m[1]);
    $display("associative array element: %0d", aa["k"]);
    $display("structure member: %0d", s.b);
    $display("queue size: %0d", q.size());
    $display("in a function: %0d", f);
    $display("write before the wait: %0d", woke);
  end
endmodule
